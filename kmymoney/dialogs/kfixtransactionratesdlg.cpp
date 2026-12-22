/*
    SPDX-FileCopyrightText: 2026 Eric Stevens <hilderic@stevensvanham.eu>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "kfixtransactionratesdlg.h"

#include <cmath>
#include <memory>

// ----------------------------------------------------------------------------
// QT Includes

#include <QDialogButtonBox>
#include <QHash>
#include <QHeaderView>
#include <QLocale>
#include <QMap>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KLocalizedString>
#include <KMessageBox>

// ----------------------------------------------------------------------------
// Project Includes

#include "kmmyesno.h"
#include "kmymoneydateedit.h"
#include "kmymoneysettings.h"
#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"
#include "mymoneysplit.h"
#include "mymoneytransaction.h"
#include "mymoneytransactionfilter.h"
#include "mymoneyutils.h"
#include "onlinepriceupdater.h"

#include "ui_kfixtransactionratesdlg.h"

namespace {
enum Column {
    DateColumn,
    AccountColumn,
    TransactionCurrencyColumn,
    AccountCurrencyColumn,
    ValueColumn,
    OldAmountColumn,
    NewAmountColumn,
    OldRateColumn,
    NewRateColumn,
    DifferenceColumn,
    CurrentSourceColumn,
    SourceColumn,
    NotesColumn,
    ColumnCount,
};

/**
 * Shows @a rate with the price precision of the two currencies, but with at least four
 * significant digits, so that the rate of a currency with a small unit is not rounded to nothing.
 */
QString formatRate(const MyMoneyMoney& rate, int precision)
{
    if (!rate.isZero() && rate < MyMoneyMoney::ONE) {
        const auto value = qAbs(rate.toDouble());
        while (precision < 12 && value * std::pow(10.0, precision) < 1000) {
            ++precision;
        }
    }
    return rate.formatMoney(QString(), precision);
}
}

KFixTransactionRatesDlg::KFixTransactionRatesDlg(QWidget* parent)
    : QDialog(parent)
    , ui(new Ui::KFixTransactionRatesDlg)
{
    ui->setupUi(this);

    ui->m_list->setColumnCount(ColumnCount);
    ui->m_list->setHeaderLabels({i18nc("@title:column", "Date"),
                                 i18nc("@title:column", "Account"),
                                 i18nc("@title:column", "Transaction currency"),
                                 i18nc("@title:column", "Account currency"),
                                 i18nc("@title:column", "Amount of the transaction"),
                                 i18nc("@title:column", "Old amount"),
                                 i18nc("@title:column", "New amount"),
                                 i18nc("@title:column", "Old rate"),
                                 i18nc("@title:column", "New rate"),
                                 i18nc("@title:column", "Difference"),
                                 i18nc("@title:column", "Current rate source"),
                                 i18nc("@title:column", "New rate source"),
                                 i18nc("@title:column", "Notes")});

    ui->m_account->addItem(i18n("All accounts"), QString());
    {
        const auto file = MyMoneyFile::instance();
        QList<MyMoneyAccount> accounts;
        file->accountList(accounts);
        QMap<QString, QString> names;
        for (const auto& account : std::as_const(accounts)) {
            if (account.accountType() == eMyMoney::Account::Type::Stock || account.accountType() == eMyMoney::Account::Type::Equity) {
                continue;
            }
            names.insert(file->accountToCategory(account.id()), account.id());
        }
        for (auto it = names.cbegin(); it != names.cend(); ++it) {
            ui->m_account->addItem(it.key(), it.value());
        }
    }
    ui->m_from->setDate(KMyMoneySettings::firstFiscalDate());
    ui->m_to->setDate(QDate::currentDate());

    auto applyButton = ui->m_buttonBox->button(QDialogButtonBox::Apply);
    applyButton->setText(i18nc("@action:button", "Apply selected"));
    applyButton->setEnabled(false);

    connect(ui->m_scanButton, &QPushButton::clicked, this, &KFixTransactionRatesDlg::slotScan);
    connect(ui->m_selectAll, &QPushButton::clicked, this, &KFixTransactionRatesDlg::slotSelectAll);
    connect(ui->m_selectNone, &QPushButton::clicked, this, &KFixTransactionRatesDlg::slotSelectNone);
    connect(applyButton, &QPushButton::clicked, this, &KFixTransactionRatesDlg::slotApply);
    connect(ui->m_list, &QTreeWidget::itemChanged, this, &KFixTransactionRatesDlg::slotUpdateSummary);
}

// the destructor must be defined here, where the class of the user interface is complete
KFixTransactionRatesDlg::~KFixTransactionRatesDlg() = default;

QList<KFixTransactionRatesDlg::Change> KFixTransactionRatesDlg::collectChanges() const
{
    QList<Change> changes;
    const auto file = MyMoneyFile::instance();

    MyMoneyTransactionFilter filter;
    filter.setDateFilter(ui->m_from->date(), ui->m_to->date());
    const auto accountId = ui->m_account->currentData().toString();
    if (!accountId.isEmpty()) {
        filter.addAccount(accountId);
    }
    QList<MyMoneyTransaction> transactions;
    file->transactionList(transactions, filter);

    QHash<QString, MyMoneyAccount> accounts;
    QHash<QString, bool> isCurrency;
    QHash<QString, MyMoneyPrice> prices;

    auto account = [&](const QString& id) {
        auto it = accounts.find(id);
        if (it == accounts.end()) {
            MyMoneyAccount acc;
            try {
                acc = file->account(id);
            } catch (const MyMoneyException&) {
            }
            it = accounts.insert(id, acc);
        }
        return it.value();
    };
    auto currency = [&](const QString& id) {
        auto it = isCurrency.find(id);
        if (it == isCurrency.end()) {
            bool value = false;
            try {
                value = file->security(id).isCurrency();
            } catch (const MyMoneyException&) {
            }
            it = isCurrency.insert(id, value);
        }
        return it.value();
    };

    const auto priceList = file->priceList();
    const auto official = KMyMoneySettings::officialPriceSource();
    QSet<QString> processed;
    for (const auto& transaction : std::as_const(transactions)) {
        // the list has an entry for each split of a transaction
        if (processed.contains(transaction.id())) {
            continue;
        }
        processed.insert(transaction.id());
        const auto transactionCurrencyId = transaction.commodity();
        if (transactionCurrencyId.isEmpty() || !currency(transactionCurrencyId)) {
            continue;
        }
        const auto splits = transaction.splits();

        // the splits in the currency of the transaction, or of an investment, are the source of the amount
        QStringList sourceSplitIds;
        for (const auto& split : splits) {
            const auto acc = account(split.accountId());
            if (acc.id().isEmpty()) {
                continue;
            }
            if (acc.accountType() == eMyMoney::Account::Type::Stock || acc.currencyId() == transactionCurrencyId) {
                sourceSplitIds << split.id();
            }
        }
        if (sourceSplitIds.isEmpty()) {
            continue;
        }

        for (const auto& split : splits) {
            const auto acc = account(split.accountId());
            // the amount of a split in an account that holds money is the amount of the bank
            if (acc.id().isEmpty() || acc.accountType() == eMyMoney::Account::Type::Stock || acc.currencyId() == transactionCurrencyId
                || !currency(acc.currencyId()) || OnlinePriceUpdater::isRealMoneyAccount(acc.accountType())) {
                continue;
            }

            // a rate that was entered by hand has the note of the source User; like the update of the prices, this tool leaves it alone
            QDate noteDate;
            QString noteSource;
            const bool hasNote = split.exchangeRateOrigin(noteDate, noteSource);
            const bool manual = hasNote && (noteSource == QLatin1String("User") || noteSource == i18nc("@info price source", "User"));
            if (manual && !ui->m_includeManual->isChecked()) {
                continue;
            }
            const auto splitState = split.reconcileFlag();
            const bool reconciled = (splitState == eMyMoney::Split::State::Reconciled) || (splitState == eMyMoney::Split::State::Frozen);
            if (reconciled && !ui->m_includeReconciled->isChecked()) {
                continue;
            }

            const auto key = QStringLiteral("%1 %2 %3").arg(transactionCurrencyId, acc.currencyId(), transaction.postDate().toString(Qt::ISODate));
            auto priceIt = prices.find(key);
            if (priceIt == prices.end()) {
                // the rate of the official source for the day, or the last one before it, wins over a price of another source for the day
                auto price = OnlinePriceUpdater::officialPrice(priceList, transactionCurrencyId, acc.currencyId(), transaction.postDate(), official);
                if (!price.isValid()) {
                    price = file->price(transactionCurrencyId, acc.currencyId(), transaction.postDate());
                }
                priceIt = prices.insert(key, price);
            }
            if (!priceIt.value().isValid()) {
                continue;
            }
            // the price of an online source for today is a live value, it is final only the next day
            if (priceIt.value().date() >= QDate::currentDate() && OnlinePriceUpdater::isOnlineSource(priceIt.value().source())) {
                continue;
            }
            const auto rate = priceIt.value().rate(acc.currencyId());
            // a price of exactly one between different currencies is a placeholder
            if (rate.isZero() || rate == MyMoneyMoney::ONE) {
                continue;
            }

            const auto accountCurrency = file->security(acc.currencyId());
            const auto fraction = accountCurrency.smallestAccountFraction();
            const MyMoneyMoney newShares = (split.value() * rate).convert(fraction);
            const MyMoneyMoney oldShares = split.shares();
            // the price of the split in the currency of the account is replaced, too
            const MyMoneyMoney newPrice = newShares.isZero()
                ? MyMoneyMoney()
                : (split.value().abs() / newShares.abs()).convert(MyMoneyMoney::precToDenom(accountCurrency.pricePrecision()));
            // an amount that is right already still gets the note of its source, when the note is missing or names another price
            // (a split without an amount cannot keep the note, so it is never listed for the note alone)
            const bool noteDiffers = !split.value().isZero() && (!hasNote || noteDate != priceIt.value().date() || noteSource != priceIt.value().source());
            if (newShares == oldShares && !noteDiffers) {
                continue;
            }
            Change change;
            change.transactionId = transaction.id();
            change.splitId = split.id();
            change.sourceSplitIds = sourceSplitIds;
            change.date = transaction.postDate();
            change.accountName = file->accountToCategory(acc.id());
            change.transactionCurrency = transactionCurrencyId;
            change.accountCurrency = acc.currencyId();
            change.value = split.value();
            change.oldShares = oldShares;
            change.newShares = newShares;
            change.newPrice = newPrice;
            change.rate = rate;
            change.precision = MyMoneyMoney::denomToPrec(fraction);
            change.manual = manual;
            change.priceSource = priceIt.value().source();
            if (hasNote) {
                change.currentSource =
                    noteDate == transaction.postDate() ? noteSource : QStringLiteral("%1 (%2)").arg(noteSource, noteDate.toString(Qt::ISODate));
            }
            change.unconverted = split.shares() == split.value();
            change.priceDate = priceIt.value().date();
            change.reconciled = reconciled;
            changes.append(change);
        }
    }
    return changes;
}

void KFixTransactionRatesDlg::slotScan()
{
    ui->m_list->setSortingEnabled(false);
    ui->m_list->clear();
    m_changes = collectChanges();

    for (int i = 0; i < m_changes.count(); ++i) {
        const auto& change = m_changes.at(i);
        auto item = new QTreeWidgetItem(ui->m_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(DateColumn, Qt::Checked);
        item->setData(DateColumn, Qt::UserRole, i);
        item->setText(DateColumn, change.date.toString(Qt::ISODate));
        item->setText(AccountColumn, change.accountName);
        item->setText(TransactionCurrencyColumn, change.transactionCurrency);
        item->setText(AccountCurrencyColumn, change.accountCurrency);
        // the amount of the transaction is the one that stays, in the currency of the transaction
        const auto transactionFraction = MyMoneyFile::instance()->security(change.transactionCurrency).smallestAccountFraction();
        item->setText(ValueColumn, change.value.formatMoney(QString(), MyMoneyMoney::denomToPrec(transactionFraction)));
        item->setText(OldAmountColumn, change.oldShares.formatMoney(QString(), change.precision));
        item->setText(NewAmountColumn, change.newShares.formatMoney(QString(), change.precision));
        for (int column : {ValueColumn, OldAmountColumn, NewAmountColumn, OldRateColumn, NewRateColumn, DifferenceColumn}) {
            item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
        }

        // rates as units of the account currency for one unit of the transaction currency
        const auto ratePrecision = qMax(MyMoneyFile::instance()->security(change.transactionCurrency).pricePrecision(),
                                        MyMoneyFile::instance()->security(change.accountCurrency).pricePrecision());
        if (!change.value.isZero()) {
            item->setText(OldRateColumn, formatRate(change.oldShares / change.value, ratePrecision));
        }
        item->setText(NewRateColumn, formatRate(change.rate, ratePrecision));
        if (!change.currentSource.isEmpty()) {
            item->setText(CurrentSourceColumn, change.currentSource);
        } else if (change.unconverted) {
            item->setText(CurrentSourceColumn, i18nc("@item the amounts are equal, the split was not converted", "not converted"));
        } else {
            item->setText(CurrentSourceColumn, i18nc("@item the split has no note about the source of its rate", "no note"));
        }
        item->setText(SourceColumn,
                      change.priceDate == change.date ? change.priceSource
                                                      : QStringLiteral("%1 (%2)").arg(change.priceSource, change.priceDate.toString(Qt::ISODate)));
        if (!change.oldShares.isZero()) {
            const auto difference = (change.newShares - change.oldShares) / change.oldShares * MyMoneyMoney(100, 1);
            item->setText(DifferenceColumn, QLocale().toString(difference.toDouble(), 'f', 2) + QLatin1Char('%'));
        }
        QStringList notes;
        if (change.currentSource.isEmpty() && !change.unconverted) {
            notes << i18nc("@item the rate has no note, its origin is unknown", "origin unknown, check before applying");
        }
        if (change.manual) {
            notes << i18nc("@item split with a manual rate", "manual rate");
        }
        if (change.reconciled) {
            notes << i18nc("@item reconciled split", "reconciled");
        }
        item->setText(NotesColumn, notes.join(QLatin1String(", ")));
    }
    for (int column = 0; column < ColumnCount; ++column) {
        ui->m_list->resizeColumnToContents(column);
    }
    ui->m_list->setSortingEnabled(true);
    ui->m_list->sortByColumn(DateColumn, Qt::AscendingOrder);
    slotUpdateSummary();
}

void KFixTransactionRatesDlg::setSelected(bool selected)
{
    for (int row = 0; row < ui->m_list->topLevelItemCount(); ++row) {
        ui->m_list->topLevelItem(row)->setCheckState(DateColumn, selected ? Qt::Checked : Qt::Unchecked);
    }
    slotUpdateSummary();
}

void KFixTransactionRatesDlg::slotSelectAll()
{
    setSelected(true);
}

void KFixTransactionRatesDlg::slotSelectNone()
{
    setSelected(false);
}

void KFixTransactionRatesDlg::slotUpdateSummary()
{
    int selected = 0;
    for (int row = 0; row < ui->m_list->topLevelItemCount(); ++row) {
        if (ui->m_list->topLevelItem(row)->checkState(DateColumn) == Qt::Checked) {
            ++selected;
        }
    }
    ui->m_summary->setText(i18np("%2 of %1 split selected", "%2 of %1 splits selected", ui->m_list->topLevelItemCount(), selected));
    ui->m_buttonBox->button(QDialogButtonBox::Apply)->setEnabled(selected > 0);
}

void KFixTransactionRatesDlg::slotApply()
{
    // the changes to apply, grouped by transaction
    QMap<QString, QList<int>> byTransaction;
    int selected = 0;
    for (int row = 0; row < ui->m_list->topLevelItemCount(); ++row) {
        const auto item = ui->m_list->topLevelItem(row);
        if (item->checkState(DateColumn) == Qt::Checked) {
            byTransaction[m_changes.at(item->data(DateColumn, Qt::UserRole).toInt()).transactionId].append(item->data(DateColumn, Qt::UserRole).toInt());
            ++selected;
        }
    }
    if (selected == 0) {
        return;
    }
    if (KMessageBox::questionTwoActions(
            this,
            i18np("The rate of %1 split will be changed. You can undo this with Edit / Undo, and the file is only changed on disk when you save it. "
                  "Do you want to continue?",
                  "The rate of %1 splits will be changed. You can undo this with Edit / Undo, and the file is only changed on disk when you save it. "
                  "Do you want to continue?",
                  selected),
            i18n("Fix transaction rates"),
            KMMYesNo::yes(),
            KMMYesNo::no())
        != KMessageBox::PrimaryAction) {
        return;
    }

    const auto file = MyMoneyFile::instance();
    int changed = 0;
    QStringList failures;
    MyMoneyFileTransaction ft(i18nc("Undo action description", "Fix transaction rates"), true);
    try {
        file->blockSignals(true);
        for (auto it = byTransaction.cbegin(); it != byTransaction.cend(); ++it) {
            try {
                auto transaction = file->transaction(it.key());
                for (const int index : it.value()) {
                    const auto& change = m_changes.at(index);
                    auto split = transaction.splitById(change.splitId);
                    split.setShares(change.newShares);
                    split.setPrice(change.newPrice);
                    split.setExchangeRateOrigin(change.priceDate, change.priceSource);
                    transaction.modifySplit(split);
                    for (const auto& sourceId : change.sourceSplitIds) {
                        auto source = transaction.splitById(sourceId);
                        if (source.price() != MyMoneyMoney::ONE) {
                            source.setPrice(MyMoneyMoney::ONE);
                            transaction.modifySplit(source);
                        }
                    }
                }
                file->modifyTransaction(transaction);
                changed += it.value().count();
            } catch (const MyMoneyException& e) {
                failures << QStringLiteral("%1: %2").arg(it.key(), QString::fromUtf8(e.what()));
            }
        }
        file->blockSignals(false);
        ft.commit();
    } catch (const MyMoneyException& e) {
        file->blockSignals(false);
        KMessageBox::error(this, i18n("Unable to change the transactions: %1", QString::fromUtf8(e.what())), i18n("Fix transaction rates"));
        return;
    }

    // the message names only the first five failures, to keep it short
    QString message = i18np("The rate of %1 split was changed.", "The rate of %1 splits was changed.", changed);
    if (!failures.isEmpty()) {
        message += QLatin1Char('\n') + i18np("%1 transaction could not be changed:", "%1 transactions could not be changed:", failures.count())
            + QLatin1Char('\n') + failures.mid(0, 5).join(QLatin1Char('\n'));
    }
    KMessageBox::information(this, message, i18n("Fix transaction rates"));
    slotScan();
}
