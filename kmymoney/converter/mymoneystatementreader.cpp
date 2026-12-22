/*
    SPDX-FileCopyrightText: 2000-2004 Michael Edwardes <mte@users.sourceforge.net>
    SPDX-FileCopyrightText: 2000-2004 Javier Campos Morales <javi_c@users.sourceforge.net>
    SPDX-FileCopyrightText: 2000-2004 Felix Rodriguez <frodriguez@users.sourceforge.net>
    SPDX-FileCopyrightText: 2000-2004 John C <thetacoturtle@users.sourceforge.net>
    SPDX-FileCopyrightText: 2000-2004 Thomas Baumgart <ipwizard@users.sourceforge.net>
    SPDX-FileCopyrightText: 2000-2004 Kevin Tambascio <ktambascio@users.sourceforge.net>
    SPDX-FileCopyrightText: 2000-2004 Ace Jones <acejones@users.sourceforge.net>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "mymoneystatementreader.h"

// ----------------------------------------------------------------------------
// QT Headers

#include <algorithm>

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QList>
#include <QStringList>
#include <QVBoxLayout>

// ----------------------------------------------------------------------------
// KDE Headers

#include <KConfig>
#include <KConfigGroup>
#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSharedConfig>

// ----------------------------------------------------------------------------
// Project Headers

#include "accountsmodel.h"
#include "amountedit.h"
#include "dialogenums.h"
#include "existingtransactionmatchfinder.h"
#include "institutionsmodel.h"
#include "kaccountselectdlg.h"
#include "kmmyesno.h"
#include "kmymoneyaccountcombo.h"
#include "kmymoneymvccombo.h"
#include "kmymoneysettings.h"
#include "kmymoneyutils.h"
#include "knewaccountwizard.h"
#include "knewinvestmentwizard.h"
#include "mymoneyaccount.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneypayee.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"
#include "mymoneystatement.h"
#include "mymoneytransactionfilter.h"
#include "mymoneyutils.h"
#include "payeesmodel.h"
#include "scheduledtransactionmatchfinder.h"
#include "statementmodel.h"
#include "tagsmodel.h"
#include "transactionmatcher.h"

using namespace eMyMoney;

bool matchNotEmpty(const QString& l, const QString& r)
{
    return !l.isEmpty() && QString::compare(l, r, Qt::CaseInsensitive) == 0;
}

/**
 * Returns true if @a matchedTransaction and @a importedTransaction are both
 * transfers between the same two accounts.
 */
static bool isMatchedTransfer(const MyMoneyTransaction& importedTransaction,
                              const MyMoneySplit& importedSplit,
                              const MyMoneyTransaction& matchedTransaction,
                              const MyMoneySplit& matchedSplit)
{
    if (importedTransaction.splitCount() != 2 || matchedTransaction.splitCount() != 2) {
        return false;
    }

    QString importedOtherAccountId;
    for (const auto& split : importedTransaction.splits()) {
        if (split.accountId() != importedSplit.accountId()) {
            importedOtherAccountId = split.accountId();
        }
    }
    QString matchedOtherAccountId;
    for (const auto& split : matchedTransaction.splits()) {
        if (split.accountId() != matchedSplit.accountId()) {
            matchedOtherAccountId = split.accountId();
        }
    }
    return !importedOtherAccountId.isEmpty() && (importedOtherAccountId == matchedOtherAccountId);
}

Q_GLOBAL_STATIC_WITH_ARGS(StatementModel, globalStatementModel, (nullptr, nullptr));

class MyMoneyStatementReader::Private
{
public:
    Private()
        : transactionsCount(0)
        , transactionsAdded(0)
        , transactionsMatched(0)
        , transactionsDuplicate(0)
        , m_skipCategoryMatching(true)
        , scannedCategories(false)
    {
    }

    const QString& feeId(const MyMoneyAccount& invAcc);
    const QString& interestId(const MyMoneyAccount& invAcc);
    QString interestId(const QString& name);
    QString expenseId(const QString& name);
    QString feeId(const QString& name);
    void assignUniqueBankID(MyMoneySplit& s, const MyMoneyStatement::Transaction& t_in);
    void setupPrice(MyMoneySplit& s, const MyMoneyAccount& splitAccount, const MyMoneyAccount& transactionAccount, const QDate& postDate);

    MyMoneyAccount lastAccount;
    MyMoneyAccount m_account;
    MyMoneyAccount m_brokerageAccount;
    QList<MyMoneyPayee> payees;
    int transactionsCount;
    int transactionsAdded;
    int transactionsMatched;
    int transactionsDuplicate;
    QStringList transactionsWithSplits; ///< added by this import with the splits found in the statement
    QMap<QString, bool> uniqIds;
    QMap<QString, MyMoneySecurity> securitiesBySymbol;
    QMap<QString, MyMoneySecurity> securitiesByName;
    bool m_skipCategoryMatching;
    QDate m_oldestPostDate;
    QModelIndex statementIdx;

private:
    void scanCategories(QString& id, const MyMoneyAccount& invAcc, const MyMoneyAccount& parentAccount, const QString& defaultName);
    /**
     * This method tries to figure out the category to be used for fees and interest
     * from previous transactions in the given @a investmentAccount and returns the
     * ids of those categories in @a feesId and @a interestId. The last used category
     * will be returned.
     */
    void previouslyUsedCategories(const QString& investmentAccount, QString& feesId, QString& interestId);

    QString nameToId(const QString& name, const MyMoneyAccount& parent);

private:
    QString m_feeId;
    QString m_interestId;
    bool scannedCategories;
};

const QString& MyMoneyStatementReader::Private::feeId(const MyMoneyAccount& invAcc)
{
    scanCategories(m_feeId, invAcc, MyMoneyFile::instance()->expense(), i18n("_Fees"));
    return m_feeId;
}

const QString& MyMoneyStatementReader::Private::interestId(const MyMoneyAccount& invAcc)
{
    scanCategories(m_interestId, invAcc, MyMoneyFile::instance()->income(), i18n("_Dividend"));
    return m_interestId;
}

QString MyMoneyStatementReader::Private::nameToId(const QString& name, const MyMoneyAccount& parent)
{
    //  Adapted from KMyMoneyApp::createAccount(MyMoneyAccount& newAccount, MyMoneyAccount& parentAccount, MyMoneyAccount& brokerageAccount, MyMoneyMoney
    //  openingBal) Needed to find/create category:sub-categories
    MyMoneyFile* file = MyMoneyFile::instance();

    QString id = file->categoryToAccount(name, Account::Type::Unknown);
    // if it does not exist, we have to create it
    if (id.isEmpty()) {
        MyMoneyAccount newAccount;
        MyMoneyAccount parentAccount = parent;
        newAccount.setName(name);
        int pos;
        // check for ':' in the name and use it as separator for a hierarchy
        while ((pos = newAccount.name().indexOf(MyMoneyFile::AccountSeparator)) != -1) {
            QString part = newAccount.name().left(pos);
            QString remainder = newAccount.name().mid(pos + 1);
            const MyMoneyAccount& existingAccount = file->subAccountByName(parentAccount, part);
            if (existingAccount.id().isEmpty()) {
                newAccount.setName(part);
                newAccount.setAccountType(parentAccount.accountType());
                file->addAccount(newAccount, parentAccount);
                parentAccount = newAccount;
            } else {
                parentAccount = existingAccount;
            }
            newAccount.setParentAccountId(QString()); // make sure, there's no parent
            newAccount.clearId(); // and no id set for adding
            newAccount.removeAccountIds(); // and no sub-account ids
            newAccount.setName(remainder);
        } // end while
        newAccount.setAccountType(parentAccount.accountType());

        // make sure we have a currency. If none is assigned, we assume base currency
        if (newAccount.currencyId().isEmpty())
            newAccount.setCurrencyId(file->baseCurrency().id());

        file->addAccount(newAccount, parentAccount);
        id = newAccount.id();
    }
    return id;
}

QString MyMoneyStatementReader::Private::expenseId(const QString& name)
{
    MyMoneyAccount parent = MyMoneyFile::instance()->expense();
    return nameToId(name, parent);
}

QString MyMoneyStatementReader::Private::interestId(const QString& name)
{
    MyMoneyAccount parent = MyMoneyFile::instance()->income();
    return nameToId(name, parent);
}

QString MyMoneyStatementReader::Private::feeId(const QString& name)
{
    MyMoneyAccount parent = MyMoneyFile::instance()->expense();
    return nameToId(name, parent);
}

void MyMoneyStatementReader::Private::previouslyUsedCategories(const QString& investmentAccount, QString& feesId, QString& interestId)
{
    feesId.clear();
    interestId.clear();
    MyMoneyFile* file = MyMoneyFile::instance();
    try {
        MyMoneyAccount acc = file->account(investmentAccount);
        MyMoneyTransactionFilter filter(investmentAccount);
        filter.setReportAllSplits(false);
        // since we assume an investment account here, we need to collect the stock accounts as well
        filter.addAccount(acc.accountList());
        QList<QPair<MyMoneyTransaction, MyMoneySplit>> list;
        file->transactionList(list, filter);
        QList<QPair<MyMoneyTransaction, MyMoneySplit>>::const_iterator it_t;
        for (it_t = list.cbegin(); it_t != list.cend(); ++it_t) {
            const MyMoneyTransaction& t = (*it_t).first;
            MyMoneySplit s = (*it_t).second;

            acc = file->account(s.accountId());
            // stock split shouldn't be fee or interest because it won't play nice with dissectTransaction
            // it was caused by processTransactionEntry adding splits in wrong order != with manual transaction entering
            if (acc.accountGroup() == Account::Type::Expense || acc.accountGroup() == Account::Type::Income) {
                const auto splits = t.splits();
                for (const auto& sNew : splits) {
                    acc = file->account(sNew.accountId());
                    if (acc.accountGroup() != Account::Type::Expense && // shouldn't be fee
                        acc.accountGroup() != Account::Type::Income && // shouldn't be interest
                        ((sNew.value() != sNew.shares()) || // shouldn't be checking account...
                         (sNew.possiblyCalculatedPrice() != MyMoneyMoney::ONE))) { // ...but sometimes it may look like checking account
                        s = sNew;
                        break;
                    }
                }
            }

            MyMoneySplit assetAccountSplit;
            QList<MyMoneySplit> feeSplits;
            QList<MyMoneySplit> interestSplits;
            MyMoneySecurity security;
            MyMoneySecurity currency;
            eMyMoney::Split::InvestmentTransactionType transactionType;
            MyMoneyUtils::dissectTransaction(t, s, assetAccountSplit, feeSplits, interestSplits, security, currency, transactionType);
            if (!feeSplits.isEmpty()) {
                feesId = feeSplits.first().accountId();
                if (!interestId.isEmpty())
                    break;
            }
            if (!interestSplits.isEmpty()) {
                interestId = interestSplits.first().accountId();
                if (!feesId.isEmpty())
                    break;
            }
        }
    } catch (const MyMoneyException&) {
    }
}

void MyMoneyStatementReader::Private::scanCategories(QString& id, const MyMoneyAccount& invAcc, const MyMoneyAccount& parentAccount, const QString& defaultName)
{
    if (!scannedCategories) {
        previouslyUsedCategories(invAcc.id(), m_feeId, m_interestId);
        scannedCategories = true;
    }

    if (id.isEmpty()) {
        MyMoneyFile* file = MyMoneyFile::instance();
        MyMoneyAccount acc = file->accountByName(defaultName);
        // if it does not exist, we have to create it
        if (acc.id().isEmpty()) {
            MyMoneyAccount parent = parentAccount;
            acc.setName(defaultName);
            acc.setAccountType(parent.accountType());
            acc.setCurrencyId(parent.currencyId());
            file->addAccount(acc, parent);
        }
        id = acc.id();
    }
}

void MyMoneyStatementReader::Private::assignUniqueBankID(MyMoneySplit& s, const MyMoneyStatement::Transaction& t_in)
{
    QString base(t_in.m_strBankID);

    if (base.isEmpty()) {
        // in case the importer did not assign a bankID, we will do it here
        // we use the same algorithm as used in the KBanking plugin as this
        // has been served well for a long time already.
        auto h = MyMoneyTransaction::hash(t_in.m_strPayee.trimmed());
        h = MyMoneyTransaction::hash(t_in.m_strMemo, h);
        h = MyMoneyTransaction::hash(t_in.m_amount.toString(), h);
        base = QString("%1-%2-%3").arg(s.accountId(), t_in.m_datePosted.toString(Qt::ISODate)).arg(h, 7, 16, QChar('0'));
    }

    // make sure that id's are unique from this point on by appending a -#
    // postfix if needed
    QString hash(base);
    int idx = 1;
    for (;;) {
        QMap<QString, bool>::const_iterator it;
        it = uniqIds.constFind(hash);
        if (it == uniqIds.cend()) {
            uniqIds[hash] = true;
            break;
        }
        hash = QString("%1-%2").arg(base).arg(idx);
        ++idx;
    }

    s.setBankID(hash);
}

void MyMoneyStatementReader::Private::setupPrice(MyMoneySplit& s,
                                                 const MyMoneyAccount& splitAccount,
                                                 const MyMoneyAccount& transactionAccount,
                                                 const QDate& postDate)
{
    if (transactionAccount.currencyId() != splitAccount.currencyId()) {
        // a currency conversion is needed assume that split has already a proper value
        MyMoneyFile* file = MyMoneyFile::instance();
        MyMoneySecurity toCurrency = file->security(splitAccount.currencyId());
        MyMoneySecurity fromCurrency = file->security(transactionAccount.currencyId());
        // get the price for the transaction's date
        const MyMoneyPrice& price = file->price(fromCurrency.id(), toCurrency.id(), postDate);
        // if the price is valid calculate the shares
        if (price.isValid()) {
            const int fract = splitAccount.fraction(toCurrency);
            const MyMoneyMoney& shares = s.value() * price.rate(toCurrency.id());
            s.setShares(shares.convert(fract));
            qDebug("Setting second split shares to %s", qPrintable(s.shares().formatMoney(toCurrency.id(), 2)));
        } else {
            qDebug("No price entry was found to convert from '%s' to '%s' on '%s'",
                   qPrintable(fromCurrency.tradingSymbol()),
                   qPrintable(toCurrency.tradingSymbol()),
                   qPrintable(postDate.toString(Qt::ISODate)));
        }
    }
}

MyMoneyStatementReader::MyMoneyStatementReader()
    : d(new Private)
    , m_userAbort(false)
    , m_payeeCreationMode(eMyMoney::Account::PayeeCreation::AskUser)
    , m_ft(nullptr)
{
    m_askPayeeCategory = KMyMoneySettings::askForPayeeCategory();
}

MyMoneyStatementReader::~MyMoneyStatementReader()
{
    delete d;
}

bool MyMoneyStatementReader::anyTransactionAdded() const
{
    return (d->transactionsAdded != 0) ? true : false;
}

void MyMoneyStatementReader::setPayeeCreationMode(eMyMoney::Account::PayeeCreation creationMode)
{
    m_payeeCreationMode = creationMode;
}

void MyMoneyStatementReader::setAskPayeeCategory(bool ask)
{
    m_askPayeeCategory = ask;
}

void MyMoneyStatementReader::importStatement(const QString& url)
{
    QStringList summary;
    MyMoneyStatement s;
    if (MyMoneyStatement::readXMLFile(s, url))
        MyMoneyStatementReader::importStatement(s);
    else
        KMessageBox::error(nullptr, i18n("Error importing %1: This file is not a valid KMM statement file.", url), i18n("Invalid Statement"));
}

bool MyMoneyStatementReader::importStatement(const MyMoneyStatement& s)
{
    // keep a copy of the statement
    if (KMyMoneySettings::logImportedStatements()) {
        auto logFile = QString::fromLatin1("%1/kmm-statement-%2.txt")
                           .arg(KMyMoneySettings::logPath(), QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddThh-mm-ss.zzz")));
        MyMoneyStatement::writeXMLFile(s, logFile);
    }

    QScopedPointer<MyMoneyStatementReader> reader(new MyMoneyStatementReader);
    reader->setPayeeCreationMode(eMyMoney::Account::PayeeCreation::AutomaticCreaation);
    return reader->import(s);
}

bool MyMoneyStatementReader::import(const MyMoneyStatement& _statement)
{
    //
    // Select the account
    //

    // create a local copy, so that we can write on it
    auto statement = _statement;

    d->m_account = MyMoneyAccount();
    d->m_brokerageAccount = MyMoneyAccount();

    d->m_skipCategoryMatching = statement.m_skipCategoryMatching;
    d->transactionsWithSplits.clear();

    // if the statement source left some information about
    // the account, we use it to get the current data of it
    if (!statement.m_accountId.isEmpty()) {
        try {
            d->m_account = MyMoneyFile::instance()->account(statement.m_accountId);
        } catch (const MyMoneyException&) {
            qDebug("Received reference '%s' to unknown account in statement", qPrintable(statement.m_accountId));
        }
    }

    if (d->m_account.id().isEmpty()) {
        d->m_account.setName(statement.m_strAccountName);
        d->m_account.setNumber(statement.m_strAccountNumber);

        switch (statement.m_eType) {
        case eMyMoney::Statement::Type::Checkings:
            d->m_account.setAccountType(Account::Type::Checkings);
            break;
        case eMyMoney::Statement::Type::Savings:
            d->m_account.setAccountType(Account::Type::Savings);
            break;
        case eMyMoney::Statement::Type::Investment:
            // testing support for investment statements!
            // m_userAbort = true;
            // KMessageBox::error(kmymoney, i18n("This is an investment statement.  These are not supported currently."), i18n("Critical Error"));
            d->m_account.setAccountType(Account::Type::Investment);
            break;
        case eMyMoney::Statement::Type::CreditCard:
            d->m_account.setAccountType(Account::Type::CreditCard);
            break;
        default:
            d->m_account.setAccountType(Account::Type::Unknown);
            break;
        }

        // we ask the user only if we have some transactions to process
        if (!m_userAbort && !statement.m_listTransactions.isEmpty())
            m_userAbort = !selectOrCreateAccount(Select, d->m_account);
    }

    // open an engine transaction
    m_ft = new MyMoneyFileTransaction();

    // see if we need to update some values stored with the account
    // take into account, that an older statement might get here again

    const auto statementEndDate = statement.statementEndDate();
    const auto statementBalance = statement.m_closingBalance;
    const auto previousStatementEndDate = QDate::fromString(d->m_account.value("lastImportedTransactionDate"), Qt::ISODate);
    const auto previousStatementBalance = MyMoneyMoney(d->m_account.value("lastStatementBalance"));

    // in case balance or date differs
    if ((previousStatementBalance != statementBalance) || (previousStatementEndDate != statementEndDate)) {
        // we only update if we have a valid statement date and the previous statement date is empty or older
        if (statementEndDate.isValid() && (!previousStatementEndDate.isValid() || (statementEndDate >= previousStatementEndDate))) {
            d->m_account.setValue("lastImportedTransactionDate", statementEndDate.toString(Qt::ISODate));
            if (!statementBalance.isAutoCalc()) {
                d->m_account.setValue("lastStatementBalance", statementBalance.toString());
            } else {
                d->m_account.deletePair("lastStatementBalance");
            }

            try {
                MyMoneyFile::instance()->modifyAccount(d->m_account);
            } catch (const MyMoneyException&) {
                qDebug("Updating account in MyMoneyStatementReader::startImport failed");
            }
        }
    }

    qDebug() << "Importing statement for " << d->m_account.name();

    // invalidate previous used index
    d->statementIdx = QModelIndex();

    // create StatementModel entries
    if (!d->m_account.name().isEmpty()) {
        auto institutionId = d->m_account.institutionId();
        QString institutionName;
        if (institutionId.isEmpty()) {
            institutionId = globalStatementModel()->noInstitutionId();
            institutionName = i18nc("@info Group name for accounts with no assigned institution", "No institution");
        } else {
            const auto institutionIdx = MyMoneyFile::instance()->institutionsModel()->indexById(institutionId);
            institutionName = institutionIdx.data(eMyMoney::Model::AccountNameRole).toString();
        }
        auto groupIdx = globalStatementModel()->indexById(institutionId);
        if (!groupIdx.isValid()) {
            groupIdx = globalStatementModel()->addItem(institutionId, institutionName, QModelIndex());
        }

        // now we have an institution item and we can add the account item
        d->statementIdx = globalStatementModel()->addItem(d->m_account.id(), d->m_account.name(), groupIdx);
    }

    //
    // Determine oldest transaction date
    // (we will use that as opening date for security accounts)
    //
    d->m_oldestPostDate = QDate::currentDate();
    for (const auto& transaction : statement.m_listTransactions) {
        if (transaction.m_datePosted < d->m_oldestPostDate) {
            d->m_oldestPostDate = transaction.m_datePosted;
        }
    }

    //
    // Process the securities
    //
    QList<MyMoneyStatement::Security>::iterator it_s = statement.m_listSecurities.begin();
    while (it_s != statement.m_listSecurities.end()) {
        processSecurityEntry(*it_s);
        ++it_s;
    }

    //
    // Process the transactions
    //

    if (!m_userAbort) {
        try {
            qDebug("Processing transactions (%s)", qPrintable(d->m_account.name()));
            QList<MyMoneyStatement::Transaction>::iterator it_t = statement.m_listTransactions.begin();
            while (it_t != statement.m_listTransactions.end() && !m_userAbort) {
                processTransactionEntry(*it_t);
                ++it_t;
            }
            // do this last, so that transfers with the same payee have been matched before
            if (!m_userAbort)
                matchRemainingTransfers();
            qDebug("Processing transactions done (%s)", qPrintable(d->m_account.name()));

        } catch (const MyMoneyException& e) {
            if (QString::fromLatin1(e.what()).contains("USERABORT"))
                m_userAbort = true;
            else
                qDebug("Caught exception from processTransactionEntry() not caused by USERABORT: %s", e.what());
        }
    }

    //
    // process price entries
    //
    if (!m_userAbort) {
        try {
            KMyMoneyUtils::processPriceList(statement);
        } catch (const MyMoneyException& e) {
            if (QString::fromLatin1(e.what()).contains("USERABORT"))
                m_userAbort = true;
            else
                qDebug("Caught exception from processPriceEntry() not caused by USERABORT: %s", e.what());
        }
    }

    bool rc = false;

    // delete all payees created in vain
    int payeeCount = d->payees.count();
    QList<MyMoneyPayee>::const_iterator it_p;
    for (it_p = d->payees.cbegin(); it_p != d->payees.cend(); ++it_p) {
        try {
            MyMoneyFile::instance()->removePayee(*it_p);
            --payeeCount;
        } catch (const MyMoneyException&) {
            // if we can't delete it, it must be in use which is ok for us
        }
    }

    const auto model = globalStatementModel();
    model->setData(d->statementIdx, QVariant::fromValue<MyMoneyMoney>(statement.m_closingBalance), eMyMoney::Model::StatementBalanceRole);
    model->setData(d->statementIdx, statement.m_dateEnd, eMyMoney::Model::StatementEndDateRole);
    model->setData(d->statementIdx, d->transactionsCount, eMyMoney::Model::StatementTransactionCountRole);
    model->setData(d->statementIdx, d->transactionsAdded, eMyMoney::Model::StatementTransactionsAddedRole);
    model->setData(d->statementIdx, d->transactionsMatched, eMyMoney::Model::StatementTransactionsMatchedRole);
    model->setData(d->statementIdx, d->transactionsDuplicate, eMyMoney::Model::StatementTransactionDuplicatesRole);
    model->setData(d->statementIdx, payeeCount, eMyMoney::Model::StatementPayeesCreatedRole);

    // remove the Don't ask again entries
    KSharedConfigPtr config = KSharedConfig::openConfig();
    KConfigGroup grp = config->group(QString::fromLatin1("Notification Messages"));
    QStringList::const_iterator it;

    for (it = m_dontAskAgain.cbegin(); it != m_dontAskAgain.cend(); ++it) {
        grp.deleteEntry(*it);
    }
    config->sync();
    m_dontAskAgain.clear();

    rc = !m_userAbort;

    // finish the transaction
    if (rc)
        m_ft->commit();
    delete m_ft;
    m_ft = nullptr;

    qDebug("Importing statement for '%s' done", qPrintable(d->m_account.name()));

    return rc;
}

void MyMoneyStatementReader::processSecurityEntry(const MyMoneyStatement::Security& sec_in)
{
    // For a security entry, we will just make sure the security exists in the
    // file. It will not get added to the investment account until it's called
    // for in a transaction.
    MyMoneyFile* file = MyMoneyFile::instance();

    // check if we already have the security
    // In a statement, we do not know what type of security this is, so we will
    // not use type as a matching factor.
    MyMoneySecurity security;
    QList<MyMoneySecurity> list = file->securityList();
    QList<MyMoneySecurity>::const_iterator it = list.cbegin();
    while (it != list.cend() && security.id().isEmpty()) {
        if (matchNotEmpty(sec_in.m_strSymbol, (*it).tradingSymbol()) || matchNotEmpty(sec_in.m_strId, (*it).value("kmm-security-id"))
            || matchNotEmpty(sec_in.m_strName, (*it).name())) {
            security = *it;
        }
        ++it;
    }

    // if the security was not found, we have to create it while not forgetting
    // to setup the type
    if (security.id().isEmpty()) {
        security.setName(sec_in.m_strName);
        security.setTradingSymbol(sec_in.m_strSymbol);
        security.setTradingCurrency(file->baseCurrency().id());
        security.setValue("kmm-security-id", sec_in.m_strId);
        security.setValue("kmm-online-source", "Yahoo Finance");
        security.setSecurityType(Security::Type::Stock);
        security.setSmallestAccountFraction(static_cast<int>(sec_in.m_smallestFraction.toDouble()));
        MyMoneyFileTransaction ft;
        try {
            file->addSecurity(security);
            ft.commit();
            qDebug() << "Created " << security.name() << " with id " << security.id();
        } catch (const MyMoneyException& e) {
            KMessageBox::error(nullptr, i18n("Error creating security record: %1", QString::fromLatin1(e.what())), i18n("Error"));
        }
    } else {
        qDebug() << "Found " << security.name() << " with id " << security.id();
    }
}

void MyMoneyStatementReader::processTransactionEntry(const MyMoneyStatement::Transaction& statementTransactionUnderImport)
{
    MyMoneyFile* file = MyMoneyFile::instance();

    MyMoneyTransaction transactionUnderImport;

    QString dbgMsg;
    dbgMsg = QString("Process on: '%1', id: '%2', symbol: '%3', amount: '%4', fees: '%5'")
                 .arg(statementTransactionUnderImport.m_datePosted.toString(Qt::ISODate),
                      statementTransactionUnderImport.m_strBankID,
                      statementTransactionUnderImport.m_strSymbol,
                      statementTransactionUnderImport.m_amount.formatMoney(QString(), 2),
                      statementTransactionUnderImport.m_fees.formatMoney(QString(), 2));
    qDebug("%s", qPrintable(dbgMsg));

    // mark it imported for the view
    transactionUnderImport.setImported();

    // TODO (Ace) We can get the commodity from the statement!!
    // Although then we would need UI to verify
    transactionUnderImport.setCommodity(d->m_account.currencyId());

    transactionUnderImport.setPostDate(statementTransactionUnderImport.m_datePosted);
    if (statementTransactionUnderImport.m_dateProcessed.isValid()) {
        transactionUnderImport.setEntryDate(statementTransactionUnderImport.m_dateProcessed);
    }
    transactionUnderImport.setMemo(statementTransactionUnderImport.m_strMemo);

    MyMoneySplit s1;
    MyMoneySplit s2;
    MyMoneySplit sFees;
    MyMoneySplit sBrokerage;

    s1.setMemo(statementTransactionUnderImport.m_strMemo);
    s1.setValue(statementTransactionUnderImport.m_amount + statementTransactionUnderImport.m_fees);
    s1.setShares(s1.value());
    s1.setNumber(statementTransactionUnderImport.m_strNumber);

    // set these values if a transfer split is needed at the very end.
    MyMoneyMoney transfervalue;

    // If the user has chosen to import into an investment account, determine the correct account to use
    MyMoneyAccount thisaccount = d->m_account;
    QString brokerageactid;

    if (thisaccount.accountType() == Account::Type::Investment) {
        // determine the brokerage account
        brokerageactid = d->m_account.value("kmm-brokerage-account");
        if (brokerageactid.isEmpty()) {
            brokerageactid = file->accountByName(statementTransactionUnderImport.m_strBrokerageAccount).id();
        }
        if (brokerageactid.isEmpty()) {
            brokerageactid = file->nameToAccount(statementTransactionUnderImport.m_strBrokerageAccount);
        }
        if (brokerageactid.isEmpty()) {
            brokerageactid = file->nameToAccount(thisaccount.brokerageName());
        }
        if (brokerageactid.isEmpty()) {
            brokerageactid = file->accountByName(thisaccount.brokerageName()).id();
        }
        if (brokerageactid.isEmpty()) {
            brokerageactid = SelectBrokerageAccount();
        }

        // find the security transacted, UNLESS this transaction didn't
        // involve any security.
        if ((statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::None)
            //  eaInterest transactions MAY have a security.
            //  && (t_in.m_eAction != MyMoneyStatement::Transaction::eaInterest)
            && (statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::Fees)) {
            // the correct account is the stock account which matches two criteria:
            // (1) it is a sub-account of the selected investment account, and
            // (2a) the symbol of the underlying security matches the security of the
            // transaction, or
            // (2b) the name of the security matches the name of the security of the transaction.

            // search through each subordinate account
            auto found = false;
            QString currencyid;
            const auto accountList = thisaccount.accountList();
            for (const auto& sAccount : accountList) {
                currencyid = file->account(sAccount).currencyId();
                auto security = file->security(currencyid);
                if (matchNotEmpty(statementTransactionUnderImport.m_strSymbol, security.tradingSymbol())
                    || matchNotEmpty(statementTransactionUnderImport.m_strSecurity, security.name())) {
                    thisaccount = file->account(sAccount);
                    found = true;
                    break;
                }
            }

            // If there was no stock account under the m_account investment account,
            // add one using the security.
            if (!found) {
                // The security should always be available, because the statement file
                // should separately list all the securities referred to in the file,
                // and when we found a security, we added it to the file.

                if (statementTransactionUnderImport.m_strSecurity.isEmpty()) {
                    KMessageBox::information(
                        nullptr,
                        i18n("This imported statement contains investment transactions with no security.  These transactions will be ignored."),
                        i18n("Security not found"),
                        QString("BlankSecurity"));
                    return;
                } else {
                    MyMoneySecurity security;
                    QList<MyMoneySecurity> list = MyMoneyFile::instance()->securityList();
                    QList<MyMoneySecurity>::const_iterator it = list.cbegin();
                    while (it != list.cend() && security.id().isEmpty()) {
                        if (matchNotEmpty(statementTransactionUnderImport.m_strSymbol, (*it).tradingSymbol())
                            || matchNotEmpty(statementTransactionUnderImport.m_strSecurity, (*it).name())) {
                            security = *it;
                        }
                        ++it;
                    }
                    if (!security.id().isEmpty()) {
                        thisaccount = MyMoneyAccount();
                        thisaccount.setName(security.name());
                        thisaccount.setAccountType(Account::Type::Stock);
                        thisaccount.setCurrencyId(security.id());
                        thisaccount.setOpeningDate(d->m_oldestPostDate);
                        currencyid = thisaccount.currencyId();

                        file->addAccount(thisaccount, d->m_account);
                        qDebug() << Q_FUNC_INFO << ": created account " << thisaccount.id() << " for security " << statementTransactionUnderImport.m_strSecurity
                                 << " under account " << d->m_account.id();
                    }
                    // this security does not exist in the file.
                    else {
                        thisaccount = MyMoneyAccount();
                        thisaccount.setName(statementTransactionUnderImport.m_strSecurity);

                        qDebug() << Q_FUNC_INFO << ": opening new investment wizard for security " << statementTransactionUnderImport.m_strSecurity
                                 << " under account " << d->m_account.id();
                        KNewInvestmentWizard::newInvestment(thisaccount, d->m_account);
                    }
                }
            }
            // Don't update price if there is no price information contained in the transaction
            if (statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::CashDividend
                && statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::Shrsin
                && statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::Shrsout) {
                // update the price, while we're here.  in the future, this should be
                // an option
                const MyMoneyPrice& price = file->price(currencyid, transactionUnderImport.commodity(), statementTransactionUnderImport.m_datePosted, true);
                if (!price.isValid()
                    && ((!statementTransactionUnderImport.m_amount.isZero() && !statementTransactionUnderImport.m_shares.isZero())
                        || !statementTransactionUnderImport.m_price.isZero())) {
                    MyMoneyPrice newprice;
                    if (!statementTransactionUnderImport.m_price.isZero()) {
                        newprice = MyMoneyPrice(currencyid,
                                                transactionUnderImport.commodity(),
                                                statementTransactionUnderImport.m_datePosted,
                                                statementTransactionUnderImport.m_price.abs(),
                                                i18n("Statement Importer"));
                    } else {
                        newprice = MyMoneyPrice(currencyid,
                                                transactionUnderImport.commodity(),
                                                statementTransactionUnderImport.m_datePosted,
                                                (statementTransactionUnderImport.m_amount / statementTransactionUnderImport.m_shares).abs(),
                                                i18n("Statement Importer"));
                    }
                    file->addPrice(newprice);
                }
            }

            // Meryll Lynch exports some strange transactions, where they create a sell transaction
            // with an amount not equal to zero and a price being zero and also shares being zero.
            // Such transaction causes a division by zero later on at some point, when the value
            // is divided by the number of shares to calculate the price. We have no idea why
            // Merrill Lynch calls this a sell, as it appears to just be some sort of dividend
            // or other payout of the amount. We simply convert this into an interest transaction.
            if (!statementTransactionUnderImport.m_amount.isZero() && statementTransactionUnderImport.m_shares.isZero()
                && (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Buy
                    || statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Sell)) {
                // needed a bit of a detour through a pointer to change a const object
                eMyMoney::Transaction::Action* p = const_cast<eMyMoney::Transaction::Action*>(&statementTransactionUnderImport.m_eAction);
                *p = (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Sell) ? eMyMoney::Transaction::Action::Interest
                                                                                                        : eMyMoney::Transaction::Action::Fees;
            }
        }
        s1.setAccountId(thisaccount.id());
        d->assignUniqueBankID(s1, statementTransactionUnderImport);

        if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::ReinvestDividend) {
            s1.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::ReinvestDividend));
            s1.setShares(statementTransactionUnderImport.m_shares);

            if (!statementTransactionUnderImport.m_price.isZero()) {
                s1.setPrice(statementTransactionUnderImport.m_price);
            } else {
                if (statementTransactionUnderImport.m_shares.isZero()) {
                    KMessageBox::information(
                        nullptr,
                        i18n("This imported statement contains investment transactions with no share amount.  These transactions will be ignored."),
                        i18n("No share amount provided"),
                        QString("BlankAmount"));
                    return;
                }
                MyMoneyMoney total = -statementTransactionUnderImport.m_amount - statementTransactionUnderImport.m_fees;
                s1.setPrice(MyMoneyMoney(
                    (total / statementTransactionUnderImport.m_shares).convertPrecision(file->security(thisaccount.currencyId()).pricePrecision())));
            }

            s2.setMemo(statementTransactionUnderImport.m_strMemo);
            if (statementTransactionUnderImport.m_strInterestCategory.isEmpty())
                s2.setAccountId(d->interestId(thisaccount));
            else
                s2.setAccountId(d->interestId(statementTransactionUnderImport.m_strInterestCategory));

            s2.setShares(-statementTransactionUnderImport.m_amount - statementTransactionUnderImport.m_fees);
            qDebug() << s1.shares().toDouble() << s2.shares().toDouble();

            // Some institutions apparently provide a negative amount for a reinvested dividend while
            // the number of shares is positive. In this case, we revert the sign.
            if (s2.shares().isPositive() == s1.shares().isPositive()) {
                s2.setShares(-s2.shares());
            }
            s2.setValue(s2.shares());
        } else if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::CashDividend) {
            // Cash dividends require setting 2 splits to get all of the information
            // in.  Split #2 will be the income split, and we'll set it to the first
            // income account.  This is a hack, but it's needed in order to get the
            // amount into the transaction.

            if (statementTransactionUnderImport.m_strInterestCategory.isEmpty())
                s2.setAccountId(d->interestId(thisaccount));
            else { //  Ensure category sub-accounts are dealt with properly
                s2.setAccountId(d->interestId(statementTransactionUnderImport.m_strInterestCategory));
            }
            s2.setShares(-statementTransactionUnderImport.m_amount - statementTransactionUnderImport.m_fees);
            s2.setValue(-statementTransactionUnderImport.m_amount - statementTransactionUnderImport.m_fees);

            // Split 1 will be the zero-amount investment split that serves to
            // mark this transaction as a cash dividend and note which stock account
            // it belongs to and which already contains the correct id and bankId
            s1.setMemo(statementTransactionUnderImport.m_strMemo);
            s1.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::Dividend));
            s1.setShares(MyMoneyMoney());
            s1.setValue(MyMoneyMoney());

            /*  at this point any fees have been taken into account already
             *  so don't deduct them again.
             *  BUG 322381
             */
            transfervalue = statementTransactionUnderImport.m_amount;
        } else if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Interest) {
            if (statementTransactionUnderImport.m_strInterestCategory.isEmpty())
                s2.setAccountId(d->interestId(thisaccount));
            else { //  Ensure category sub-accounts are dealt with properly
                if (statementTransactionUnderImport.m_amount.isPositive())
                    s2.setAccountId(d->interestId(statementTransactionUnderImport.m_strInterestCategory));
                else
                    s2.setAccountId(d->expenseId(statementTransactionUnderImport.m_strInterestCategory));
            }
            s2.setShares(-statementTransactionUnderImport.m_amount - statementTransactionUnderImport.m_fees);
            s2.setValue(-statementTransactionUnderImport.m_amount - statementTransactionUnderImport.m_fees);

            /// ***********   Add split as per Div       **********
            // Split 1 will be the zero-amount investment split that serves to
            // mark this transaction as a cash dividend and note which stock account
            // it belongs to.
            s1.setMemo(statementTransactionUnderImport.m_strMemo);
            s1.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::InterestIncome));
            s1.setShares(MyMoneyMoney());
            s1.setValue(MyMoneyMoney());
            transfervalue = statementTransactionUnderImport.m_amount;

        } else if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Fees) {
            if (statementTransactionUnderImport.m_strInterestCategory.isEmpty())
                s1.setAccountId(d->feeId(thisaccount));
            else //  Ensure category sub-accounts are dealt with properly
                s1.setAccountId(d->feeId(statementTransactionUnderImport.m_strInterestCategory));
            s1.setShares(statementTransactionUnderImport.m_amount);
            s1.setValue(statementTransactionUnderImport.m_amount);

            transfervalue = statementTransactionUnderImport.m_amount;

        } else if ((statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Buy)
                   || (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Sell)) {
            s1.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares));
            if (!statementTransactionUnderImport.m_price.isZero()) {
                s1.setPrice(statementTransactionUnderImport.m_price.abs());
            } else if (!statementTransactionUnderImport.m_shares.isZero()) {
                MyMoneyMoney total = statementTransactionUnderImport.m_amount + statementTransactionUnderImport.m_fees.abs();
                s1.setPrice(MyMoneyMoney(
                    (total / statementTransactionUnderImport.m_shares).abs().convertPrecision(file->security(thisaccount.currencyId()).pricePrecision())));
            }
            if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Buy)
                s1.setShares(statementTransactionUnderImport.m_shares.abs());
            else
                s1.setShares(-statementTransactionUnderImport.m_shares.abs());
            s1.setValue(-(statementTransactionUnderImport.m_amount + statementTransactionUnderImport.m_fees.abs()));
            transfervalue = statementTransactionUnderImport.m_amount;

        } else if ((statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Shrsin)
                   || (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Shrsout)) {
            s1.setValue(MyMoneyMoney());
            s1.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::AddShares));
            if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Shrsin) {
                s1.setShares(statementTransactionUnderImport.m_shares.abs());
            } else {
                s1.setShares(-(statementTransactionUnderImport.m_shares.abs()));
            }
        } else if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::Stksplit) {
            // For a stock split, m_shares holds the split ratio
            s1.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::SplitShares));
            s1.setShares(statementTransactionUnderImport.m_shares);
            s1.setValue(MyMoneyMoney());
            s1.setPrice(MyMoneyMoney());
        } else if (statementTransactionUnderImport.m_eAction == eMyMoney::Transaction::Action::None) {
            // User is attempting to import a non-investment transaction into this
            // investment account.  This is not supportable the way KMyMoney is
            // written.  However, if a user has an associated brokerage account,
            // we can stuff the transaction there.

            brokerageactid = d->m_account.value("kmm-brokerage-account");
            if (brokerageactid.isEmpty()) {
                brokerageactid = file->accountByName(d->m_account.brokerageName()).id();
            }
            if (!brokerageactid.isEmpty()) {
                s1.setAccountId(brokerageactid);
                d->assignUniqueBankID(s1, statementTransactionUnderImport);

                // Needed to satisfy the bankid check below.
                thisaccount = file->account(brokerageactid);
            } else {
                // Warning!! Your transaction is being thrown away.
            }
        }
        if (!statementTransactionUnderImport.m_fees.isZero()) {
            sFees.setMemo(i18n("(Fees) %1", statementTransactionUnderImport.m_strMemo));
            sFees.setValue(statementTransactionUnderImport.m_fees);
            sFees.setShares(statementTransactionUnderImport.m_fees);
            sFees.setAccountId(d->feeId(thisaccount));
        }
    } else {
        // For non-investment accounts, just use the selected account
        // Note that it is perfectly reasonable to import an investment statement into a non-investment account
        // if you really want.  The investment-specific information, such as number of shares and action will
        // be discarded in that case.
        s1.setAccountId(d->m_account.id());
        d->assignUniqueBankID(s1, statementTransactionUnderImport);
    }

    // use the payee creation mode specific to this account if set
    auto payeeCreationMode = thisaccount.payeeCreation();
    if (payeeCreationMode == eMyMoney::Account::PayeeCreation::ApplicationDefault) {
        payeeCreationMode = m_payeeCreationMode;
    }

    const auto importedPayeeName = statementTransactionUnderImport.m_strPayee;
    if (!importedPayeeName.isEmpty()) {
        qDebug() << "Start matching payee" << importedPayeeName;
        QString payeeid;
        try {
            QList<MyMoneyPayee> pList = file->payeeList();
            QList<MyMoneyPayee>::const_iterator it_p;
            QMap<int, QString> matchMap;
            for (it_p = pList.cbegin(); it_p != pList.cend(); ++it_p) {
                bool ignoreCase;
                QStringList keys;
                QStringList::const_iterator it_s;
                const auto matchType = (*it_p).matchData(ignoreCase, keys);
                switch (matchType) {
                case eMyMoney::Payee::MatchType::Disabled:
                    break;

                case eMyMoney::Payee::MatchType::Name:
                case eMyMoney::Payee::MatchType::NameExact:
                    keys << QString("%1").arg(QRegularExpression::escape((*it_p).name()));
                    if (matchType == eMyMoney::Payee::MatchType::NameExact) {
                        keys.clear();
                        keys << QString("^%1$").arg(QRegularExpression::escape((*it_p).name()));
                    }
                    // intentional fall through

                case eMyMoney::Payee::MatchType::Key:
                    for (it_s = keys.cbegin(); it_s != keys.cend(); ++it_s) {
                        QRegularExpression exp(*it_s, ignoreCase ? QRegularExpression::CaseInsensitiveOption : QRegularExpression::NoPatternOption);
                        QRegularExpressionMatch match(exp.match(importedPayeeName));
                        if (match.hasMatch()) {
                            qDebug() << "Located match for" << (*it_p).name() << (*it_p).id() << "with" << (*it_s) << "for" << match.capturedLength()
                                     << "chars";
                            matchMap[match.capturedLength()] = (*it_p).id();
                        }
                    }
                    break;
                }
            }

            // at this point we can have several scenarios:
            // a) multiple matches
            // b) a single match
            // c) no match at all
            //
            // for c) we just do nothing, for b) we take the one we found
            // in case of a) we take the one with the largest matchedLength()
            // which happens to be the last one in the map
            qDebug() << "Done matching payee" << importedPayeeName << ", Result:";
            if (matchMap.count() > 1) {
                QMap<int, QString>::const_iterator it_m = matchMap.cend();
                --it_m;
                payeeid = *it_m;
                qDebug() << "Multiple matches: using" << file->payeesModel()->itemById(payeeid).name() << payeeid;
            } else if (matchMap.count() == 1) {
                payeeid = *(matchMap.cbegin());
                qDebug() << "Single match:" << file->payeesModel()->itemById(payeeid).name() << payeeid;
            } else {
                qDebug() << "No match found";
            }

            // if we did not find a matching payee, we throw an exception and try to create it
            if (payeeid.isEmpty()) {
                throw MYMONEYEXCEPTION_CSTRING("payee not matched");
            }

            s1.setPayeeId(payeeid);

            // in case the payee name differs from the match and the memo has
            // not been changed then keep the original payee name which may contain
            // some details which are otherwise lost
            const auto payee = file->payeesModel()->itemById(payeeid);
            if ((s1.memo() == transactionUnderImport.memo()) && (payee.name().toLower() != importedPayeeName.toLower())) {
                switch (KMyMoneySettings::keepOriginalPayeeInfo()) {
                case KMyMoneySettings::DontKeep:
                    break;
                case KMyMoneySettings::AppendToMemo:
                    s1.setMemo(i18nc("Append name of payee (%1) to original memo (%2)", "%2\nOriginal payee: %1", importedPayeeName, s1.memo()));
                    break;
                case KMyMoneySettings::PrependToMemo:
                    s1.setMemo(i18nc("Prepend name of payee (%1) to original memo (%2)", "Original payee: %1\n%2", importedPayeeName, s1.memo()));
                    break;
                }
            }
        } catch (const MyMoneyException&) {
            MyMoneyPayee payee;
            int rc = payeeCreationMode == eMyMoney::Account::PayeeCreation::AutomaticCreaation ? KMessageBox::PrimaryAction : KMessageBox::SecondaryAction;

            if (payeeCreationMode == eMyMoney::Account::PayeeCreation::AskUser) {
                // Ask the user if that is what he intended to do?
                QString msg = i18n("Do you want to add \"%1\" as payee/receiver?\n\n", importedPayeeName);
                msg += i18n(
                    "Selecting \"Yes\" will create the payee, \"No\" will skip "
                    "creation of a payee record and remove the payee information "
                    "from this transaction. Selecting \"Cancel\" aborts the import "
                    "operation.\n\nIf you select \"No\" here and mark the \"Do not ask "
                    "again\" checkbox, the payee information for all following transactions "
                    "referencing \"%1\" will be removed.",
                    importedPayeeName);

                QString askKey = QString("Statement-Import-Payee-") + importedPayeeName;
                if (!m_dontAskAgain.contains(askKey)) {
                    m_dontAskAgain += askKey;
                }
                rc = KMessageBox::questionTwoActionsCancel(nullptr,
                                                           msg,
                                                           i18n("New payee/receiver"),
                                                           KMMYesNo::yes(),
                                                           KMMYesNo::no(),
                                                           KStandardGuiItem::cancel(),
                                                           askKey);
            }

            if (rc == KMessageBox::PrimaryAction) {
                // for now, we just add the payee to the pool and turn
                // on simple name matching, so that future transactions
                // with the same name don't get here again.
                //
                // In the future, we could open a dialog and ask for
                // all the other attributes of the payee, but since this
                // is called in the context of an automatic procedure it
                // might distract the user.
                payee.setName(importedPayeeName);

                // Passing a list of two keys makes sure that we don't
                // get in conflict with semi-colons in importedPayeeName
                // which might be treated as separators from earlier versions
                // otherwise.
                payee.setMatchData(eMyMoney::Payee::MatchType::Key,
                                   true,
                                   QStringList() << QString("^%1$").arg(QRegularExpression::escape(importedPayeeName)) << QString());

                if (m_askPayeeCategory) {
                    // We use a QPointer because the dialog may get deleted
                    // during exec() if the parent of the dialog gets deleted.
                    // In that case the guarded ptr will reset to 0.
                    QPointer<QDialog> dialog = new QDialog;
                    dialog->setWindowTitle(i18n("Default Category for Payee"));
                    dialog->setModal(true);

                    QWidget* mainWidget = new QWidget;
                    QVBoxLayout* topcontents = new QVBoxLayout(mainWidget);

                    // add in caption? and account combo here
                    QLabel* const label1 = new QLabel(i18n("Please select a default category for payee '%1'", importedPayeeName));
                    topcontents->addWidget(label1);

                    auto filterProxyModel = new AccountNamesFilterProxyModel(this);
                    filterProxyModel->setHideEquityAccounts(!KMyMoneySettings::expertMode());
                    filterProxyModel->setHideZeroBalancedEquityAccounts(KMyMoneySettings::hideZeroBalanceEquities());
                    filterProxyModel->setHideZeroBalancedAccounts(KMyMoneySettings::hideZeroBalanceAccounts());
                    filterProxyModel->addAccountGroup(QVector<Account::Type>{Account::Type::Asset,
                                                                             Account::Type::Liability,
                                                                             Account::Type::Equity,
                                                                             Account::Type::Income,
                                                                             Account::Type::Expense});

                    filterProxyModel->setSourceModel(MyMoneyFile::instance()->accountsModel());
                    filterProxyModel->sort(AccountsModel::Column::AccountName);

                    QPointer<KMyMoneyAccountCombo> accountCombo = new KMyMoneyAccountCombo(filterProxyModel);
                    topcontents->addWidget(accountCombo);
                    mainWidget->setLayout(topcontents);
                    QVBoxLayout* mainLayout = new QVBoxLayout;

                    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::No | QDialogButtonBox::Yes);
                    dialog->setLayout(mainLayout);
                    mainLayout->addWidget(mainWidget);
                    connect(buttonBox, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
                    connect(buttonBox, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
                    mainLayout->addWidget(buttonBox);
                    KGuiItem::assign(buttonBox->button(QDialogButtonBox::Yes), KGuiItem(i18n("Save Category")));
                    KGuiItem::assign(buttonBox->button(QDialogButtonBox::No), KGuiItem(i18n("No Category")));
                    KGuiItem::assign(buttonBox->button(QDialogButtonBox::Cancel), KGuiItem(i18n("Abort")));

                    int result = dialog->exec();

                    QString accountId;
                    if (accountCombo && !accountCombo->getSelected().isEmpty()) {
                        accountId = accountCombo->getSelected();
                    }
                    delete dialog;
                    // if they hit yes instead of no, then grab setting of account combo
                    if (result == QDialog::Accepted) {
                        payee.setDefaultAccountId(accountId);
                    } else if (result != QDialog::Rejected) {
                        // add cancel button? and throw exception like below
                        throw MYMONEYEXCEPTION_CSTRING("USERABORT");
                    }
                }

                try {
                    file->addPayee(payee);
                    qDebug("Payee '%s' created", qPrintable(payee.name()));
                    d->payees << payee;
                    payeeid = payee.id();
                    s1.setPayeeId(payeeid);

                } catch (const MyMoneyException& e) {
                    KMessageBox::detailedError(nullptr, i18n("Unable to add payee/receiver"), QString::fromLatin1(e.what()));
                }

            } else if (rc == KMessageBox::SecondaryAction) {
                s1.setPayeeId(QString());

            } else {
                throw MYMONEYEXCEPTION_CSTRING("USERABORT");
            }
        }

        if (thisaccount.accountType() != Account::Type::Stock) {
            //
            // Fill in other side of the transaction (category/etc) based on payee
            //
            // Note, this logic is lifted from KLedgerView::slotPayeeChanged(),
            // however this case is more complicated, because we have an amount and
            // a memo.  We just don't have the other side of the transaction.
            //
            // We'll search for the most recent transaction in this account with
            // this payee.  If this reference transaction is a simple 2-split
            // transaction, it's simple.  If it's a complex split, and the amounts
            // are different, we have a problem.  Somehow we have to balance the
            // transaction.  For now, we'll leave it unbalanced, and let the user
            // handle it.
            //
            const MyMoneyPayee payeeObj = MyMoneyFile::instance()->payee(payeeid);
            if (statementTransactionUnderImport.m_listSplits.isEmpty() && !payeeObj.defaultAccountId().isEmpty()) {
                MyMoneyAccount splitAccount = file->account(payeeObj.defaultAccountId());
                MyMoneySplit s;
                s.setReconcileFlag(eMyMoney::Split::State::Cleared);
                s.clearId();
                s.setBankID(QString());
                s.setShares(-s1.shares());
                s.setValue(-s1.value());
                s.setAccountId(payeeObj.defaultAccountId());
                s.setMemo(transactionUnderImport.memo());
                s.setPayeeId(payeeid);
                d->setupPrice(s, splitAccount, d->m_account, statementTransactionUnderImport.m_datePosted);
                transactionUnderImport.addSplit(s);

            } else if (statementTransactionUnderImport.m_listSplits.isEmpty() && !d->m_skipCategoryMatching) {
                MyMoneyTransactionFilter filter(thisaccount.id());
                filter.addPayee(payeeid);
                QList<MyMoneyTransaction> list;
                file->transactionList(list, filter);
                if (!list.empty()) {
                    // Default to using the most recent transaction as the reference
                    MyMoneyTransaction t_old = list.last();

                    // if there is more than one matching transaction, try to be a little
                    // smart about which one we use.  we scan them all and check if
                    // we find an exact match or use the one with the closest value

                    if (list.count() > 1) {
                        QList<MyMoneyTransaction>::const_iterator it_trans = list.cend();
                        MyMoneyMoney minDiff;
                        do {
                            --it_trans;
                            MyMoneySplit s = (*it_trans).splitByAccount(thisaccount.id());
                            if (s.value() == s1.value()) {
                                // in case of an exact match, we won't get better and we can stop.
                                // keep searching if this transaction references a closed account
                                if (!MyMoneyFile::instance()->referencesClosedAccount(*it_trans)) {
                                    t_old = *it_trans;
                                    break;
                                }
                            } else {
                                MyMoneyMoney newDiff = (s.value() - s1.value()).abs();
                                if (newDiff < minDiff || minDiff.isZero()) {
                                    // keep it if it matches better than the current match
                                    // but only if it does not reference a closed account
                                    if (!MyMoneyFile::instance()->referencesClosedAccount(*it_trans)) {
                                        minDiff = newDiff;
                                        t_old = *it_trans;
                                    }
                                }
                            }
                        } while (it_trans != list.cbegin());
                    }

                    // Only copy the splits if the transaction found does not reference a closed account
                    if (!MyMoneyFile::instance()->referencesClosedAccount(t_old)) {
                        // special care must be taken, if the old transaction references
                        // a category and vat account combination that is not effective
                        // anymore due to a change in the tax category. If that is the
                        // case, we simply don't add the old tax category to the
                        // transaction and let MyMoneyFile::updateVAT handle the correct
                        // addition of a tax split. Since we don't know the order of
                        // the splits we scan over all of them and update the
                        // transactionUnderImport at the end of the loop.
                        MyMoneySplit categorySplit;
                        MyMoneySplit taxSplit;
                        QString newVatAccountId;
                        QString oldVatAccountId;

                        for (const auto& split : t_old.splits()) {
                            // We don't need the split that covers this account,
                            // we just need the other ones.
                            if (split.accountId() != thisaccount.id()) {
                                MyMoneySplit s(split);
                                s.setReconcileFlag(eMyMoney::Split::State::NotReconciled);
                                s.clearId();
                                s.setBankID(QString());
                                s.removeMatch();

                                // in case the old transaction has two splits
                                // we simply inverse the amount of the current
                                // transaction found in s1. In other cases (more
                                // than two splits we copy all splits and don't
                                // modify the splits. This may lead to unbalanced
                                // transactions which the user has to fix manually
                                if (t_old.splits().count() == 2) {
                                    s.setShares(-s1.shares());
                                    s.setValue(-s1.value());
                                    s.setMemo(s1.memo());
                                }
                                MyMoneyAccount splitAccount = file->account(s.accountId());
                                qDebug("Adding second split to %s(%s)", qPrintable(splitAccount.name()), qPrintable(s.accountId()));
                                d->setupPrice(s, splitAccount, d->m_account, statementTransactionUnderImport.m_datePosted);
                                transactionUnderImport.addSplit(s);

                                // check for vat categories
                                if (t_old.splits().count() == 3) {
                                    if (!splitAccount.value(QLatin1String("VatAccount")).isEmpty()) {
                                        newVatAccountId = splitAccount.value(QLatin1String("VatAccount"));
                                        categorySplit = s;
                                    } else {
                                        taxSplit = s;
                                        oldVatAccountId = split.accountId();
                                    }
                                }
                            }
                        }

                        // now check if we have to remove the tax split. This is
                        // the case when newVatAccountId is set and differs from
                        // oldVatAccountId.
                        if (!newVatAccountId.isEmpty()) {
                            if (newVatAccountId.compare(oldVatAccountId)) {
                                // remove the tax split
                                transactionUnderImport.removeSplit(taxSplit);
                                // and update the value of the remaining split
                                categorySplit.setShares(-s1.shares());
                                categorySplit.setValue(-s1.value());
                                transactionUnderImport.modifySplit(categorySplit);
                            }
                        }
                    }
                }
            }
        }
    }

    s1.setReconcileFlag(statementTransactionUnderImport.m_reconcile);

    // Add the 'account' split if it's needed
    if (!transfervalue.isZero()) {
        // in case the transaction has a reference to the brokerage account, we use it
        // but if brokerageactid has already been set, keep that.
        if (!statementTransactionUnderImport.m_strBrokerageAccount.isEmpty() && brokerageactid.isEmpty()) {
            brokerageactid = file->nameToAccount(statementTransactionUnderImport.m_strBrokerageAccount);
        }
        if (brokerageactid.isEmpty()) {
            brokerageactid = file->accountByName(statementTransactionUnderImport.m_strBrokerageAccount).id();
        }
        //  There is no BrokerageAccount so have to nowhere to put this split.
        if (!brokerageactid.isEmpty()) {
            sBrokerage.setMemo(statementTransactionUnderImport.m_strMemo);
            sBrokerage.setValue(transfervalue);
            sBrokerage.setShares(transfervalue);
            sBrokerage.setAccountId(brokerageactid);
            sBrokerage.setReconcileFlag(statementTransactionUnderImport.m_reconcile);
            MyMoneyAccount splitAccount = file->account(sBrokerage.accountId());
            d->setupPrice(sBrokerage, splitAccount, d->m_account, statementTransactionUnderImport.m_datePosted);
        }
    }

    if (!(sBrokerage == MyMoneySplit()))
        transactionUnderImport.addSplit(sBrokerage);

    if (!(sFees == MyMoneySplit()))
        transactionUnderImport.addSplit(sFees);

    if (!(s2 == MyMoneySplit()))
        transactionUnderImport.addSplit(s2);

    transactionUnderImport.addSplit(s1);

    // check if we need to add/update a VAT assignment
    file->updateVAT(transactionUnderImport);

    if ((statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::ReinvestDividend)
        && (statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::CashDividend)
        && (statementTransactionUnderImport.m_eAction != eMyMoney::Transaction::Action::Interest)) {
        //******************************************
        //                   process splits
        //******************************************

        QList<MyMoneyStatement::Split>::const_iterator it_s;
        for (it_s = statementTransactionUnderImport.m_listSplits.begin(); it_s != statementTransactionUnderImport.m_listSplits.end(); ++it_s) {
            auto tagIdList = [&](const QString& tags) {
                QList<QString> idList;
                const auto tagList = tags.split(QLatin1Char(':'));
                std::for_each(tagList.cbegin(), tagList.cend(), [&](const QString& tagName) {
                    const auto tagsIdxList = file->tagsModel()->indexListByName(tagName);
                    std::for_each(tagsIdxList.cbegin(), tagsIdxList.cend(), [&](const QModelIndex& idx) {
                        idList.append(idx.data(eMyMoney::Model::IdRole).toString());
                    });
                });
                return idList;
            };

            MyMoneySplit s3;
            s3.setAccountId((*it_s).m_accountId);
            MyMoneyAccount acc = file->account(s3.accountId());
            s3.setPayeeId(s1.payeeId());
            s3.setMemo((*it_s).m_strMemo);
            s3.setShares((*it_s).m_amount);
            s3.setValue((*it_s).m_amount);
            s3.setReconcileFlag((*it_s).m_reconcile);
            d->setupPrice(s3, acc, d->m_account, statementTransactionUnderImport.m_datePosted);
            s3.setTagIdList(tagIdList((*it_s).m_tags));
            transactionUnderImport.addSplit(s3);
        }
    }

    // Add the transaction
    try {
        // check for matches already stored in the engine
        TransactionMatchFinder::MatchResult result;
        d->transactionsCount++;

        ExistingTransactionMatchFinder existingTrMatchFinder(KMyMoneySettings::matchInterval());
        result = existingTrMatchFinder.findMatch(transactionUnderImport, s1);
        if (result != TransactionMatchFinder::MatchNotFound) {
            MyMoneyTransaction matchedTransaction = existingTrMatchFinder.getMatchedTransaction();
            MyMoneySplit matchedSplit = existingTrMatchFinder.getMatchedSplit();
            // on the same date, too, a split transaction needs the details which are only known to the transfer
            if (result == TransactionMatchFinder::MatchPrecise && matchedTransaction.isImported() && matchedTransaction.splitCount() > 2
                && statementTransactionUnderImport.m_listSplits.count() == 1 && matchTransferImportedLater(transactionUnderImport, s1))
                return;
            // don't match with just imported transaction, unless it is the other half of this transfer
            // Quicken can give slightly different dates to either split in a transfer and we still want
            // to match those.
            if (result == TransactionMatchFinder::MatchDuplicate || !matchedTransaction.isImported() || result == TransactionMatchFinder::MatchPrecise
                || isMatchedTransfer(transactionUnderImport, s1, matchedTransaction, matchedSplit)) {
                handleMatchingOfExistingTransaction(matchedTransaction, matchedSplit, transactionUnderImport, s1, result);
                return;
            }
            // the finder stops at the first candidate, which is not necessarily the other half of this transfer
            if (statementTransactionUnderImport.m_listSplits.count() == 1 && matchTransferImportedLater(transactionUnderImport, s1))
                return;
        }

        addTransaction(transactionUnderImport);
        ScheduledTransactionMatchFinder scheduledTrMatchFinder(thisaccount, KMyMoneySettings::matchInterval());
        auto scheduleMatch = scheduledTrMatchFinder.findMatch(transactionUnderImport, s1);
        // After a rejection, continue with the remaining candidates until the search returns MatchNotFound.
        while (scheduleMatch != TransactionMatchFinder::MatchNotFound) {
            const auto schedule = scheduledTrMatchFinder.getMatchedSchedule();
            const auto split = scheduledTrMatchFinder.getMatchedSplit();
            if (confirmAndMatchScheduledTransaction(schedule, split, transactionUnderImport, s1)) {
                return;
            }
            scheduleMatch = scheduledTrMatchFinder.findNextMatch();
        }

        // only use splits found in the statement, not those filled in from earlier transactions
        if (statementTransactionUnderImport.m_listSplits.count() > 1)
            matchTransfersInSplit(transactionUnderImport, s1);
        if (!statementTransactionUnderImport.m_listSplits.isEmpty())
            d->transactionsWithSplits << transactionUnderImport.id();

    } catch (const MyMoneyException& e) {
        QString message(i18n("Problem adding or matching imported transaction with id '%1': %2", statementTransactionUnderImport.m_strBankID, e.what()));
        qDebug("%s", qPrintable(message));

        int result = KMessageBox::warningContinueCancel(nullptr, message);
        if (result == KMessageBox::Cancel)
            throw MYMONEYEXCEPTION_CSTRING("USERABORT");
    }
}

QString MyMoneyStatementReader::SelectBrokerageAccount()
{
    if (d->m_brokerageAccount.id().isEmpty()) {
        d->m_brokerageAccount.setAccountType(Account::Type::Checkings);
        if (!m_userAbort)
            m_userAbort = !selectOrCreateAccount(Select, d->m_brokerageAccount);
    }
    return d->m_brokerageAccount.id();
}

bool MyMoneyStatementReader::selectOrCreateAccount(const SelectCreateMode /*mode*/, MyMoneyAccount& account)
{
    bool result = false;

    MyMoneyFile* file = MyMoneyFile::instance();

    QString accountId;

    // Try to find an existing account in the engine which matches this one.
    // There are two ways to be a "matching account".  The account number can
    // match the statement account OR the "StatementKey" property can match.
    // Either way, we'll update the "StatementKey" property for next time.

    QString accountNumber = account.number();
    if (!accountNumber.isEmpty()) {
        // Get a list of all accounts
        QList<MyMoneyAccount> accounts;
        file->accountList(accounts);

        // Iterate through them
        QList<MyMoneyAccount>::const_iterator it_account = accounts.cbegin();
        while (it_account != accounts.cend()) {
            if (((*it_account).value("StatementKey") == accountNumber) || ((*it_account).number() == accountNumber)) {
                MyMoneyAccount newAccount((*it_account).id(), account);
                account = newAccount;
                accountId = (*it_account).id();
                break;
            }

            ++it_account;
        }
    }

    // keep a copy for later use
    const QString originalAccountId(accountId);

    QString msg = i18n("<b>You have downloaded a statement for the following account:</b><br/><br/>");
    msg += i18n(" - Account Name: %1", account.name()) + "<br/>";
    msg += i18n(" - Account Type: %1", MyMoneyAccount::accountTypeToString(account.accountType())) + "<br/>";
    msg += i18n(" - Account Number: %1", account.number()) + "<br/>";
    msg += "<br/>";

    if (!account.name().isEmpty()) {
        if (!accountId.isEmpty())
            msg += i18n("Do you want to import transactions to this account?");

        else
            msg += i18n(
                "KMyMoney cannot determine which of your accounts to use.  You can "
                "create a new account by pressing the <b>Create</b> button "
                "or select another one manually from the selection box below.");
    } else {
        msg += i18n(
            "No account information has been found in the selected statement file. "
            "Please select an account using the selection box in the dialog or "
            "create a new account by pressing the <b>Create</b> button.");
    }

    eDialogs::Category type;
#if 0
    if (account.accountType() == Account::Type::Checkings) {
        type = eDialogs::Category::checking;
    } else if (account.accountType() == Account::Type::Savings) {
        type = eDialogs::Category::savings;
    } else if (account.accountType() == Account::Type::Investment) {
        type = eDialogs::Category::investment;
    } else if (account.accountType() == Account::Type::CreditCard) {
        type = eDialogs::Category::creditCard;
    } else {
        type = static_cast<eDialogs::Category>(eDialogs::Category::asset | eDialogs::Category::liability);
    }
#endif
    // FIXME: This is a quick fix to show all accounts in the account selection combo box
    // of the KAccountSelectDlg. This allows to select any asset or liability account during
    // statement import.
    // The real fix would be to detect the account type here
    // and add an option to show all accounts in the dialog.
    type = static_cast<eDialogs::Category>(eDialogs::Category::asset | eDialogs::Category::liability);

    QPointer<KAccountSelectDlg> accountSelect = new KAccountSelectDlg(type, "StatementImport", nullptr);
    connect(accountSelect, &KAccountSelectDlg::createAccount, this, &MyMoneyStatementReader::slotNewAccount);

    accountSelect->setHeader(i18n("Import transactions"));
    accountSelect->setDescription(msg);
    accountSelect->setAccount(account, accountId);
    accountSelect->setMode(false);
    accountSelect->showAbortButton(true);
    accountSelect->hideQifEntry();
    bool done = false;
    while (!done) {
        if (accountSelect->exec() == QDialog::Accepted && !accountSelect->selectedAccount().isEmpty()) {
            result = true;
            done = true;
            // update account data (current and previous)
            accountId = accountSelect->selectedAccount();
            account = file->account(accountId);
            MyMoneyAccount originalAccount;
            if (!originalAccountId.isEmpty()) {
                originalAccount = file->account(originalAccountId);
            }

            // if we have an account number and it differs
            // from the one we have as reference on file
            if (!accountNumber.isEmpty() && account.value("StatementKey") != accountNumber) {
                // update it on the account and remove it from the previous one
                account.setValue("StatementKey", accountNumber);
                originalAccount.deletePair(QLatin1String("StatementKey"));

                MyMoneyFileTransaction ft;
                try {
                    MyMoneyFile::instance()->modifyAccount(account);
                    if (!originalAccountId.isEmpty()) {
                        MyMoneyFile::instance()->modifyAccount(originalAccount);
                    }
                    ft.commit();
                } catch (const MyMoneyException&) {
                    qDebug("Updating account in MyMoneyStatementReader::selectOrCreateAccount failed");
                }
            }
        } else {
            if (accountSelect->aborted())
                // throw MYMONEYEXCEPTION_CSTRING("USERABORT");
                done = true;
            else
                KMessageBox::error(nullptr,
                                   QLatin1String("<html>") + i18n("You must select an account, create a new one, or press the <b>Abort</b> button.")
                                       + QLatin1String("</html>"));
        }
    }
    delete accountSelect;

    return result;
}

const MyMoneyAccount& MyMoneyStatementReader::account() const
{
    return d->m_account;
}

void MyMoneyStatementReader::handleMatchingOfExistingTransaction(MyMoneyTransaction matchedTransaction,
                                                                 MyMoneySplit matchedSplit,
                                                                 MyMoneyTransaction& importedTransaction,
                                                                 const MyMoneySplit& importedSplit,
                                                                 const TransactionMatchFinder::MatchResult& matchResult)
{
    TransactionMatcher matcher;

    switch (matchResult) {
    case TransactionMatchFinder::MatchNotFound:
        break;
    case TransactionMatchFinder::MatchDuplicate:
        d->transactionsDuplicate++;
        qDebug() << "Detected transaction duplicate";
        break;
    case TransactionMatchFinder::MatchImprecise:
    case TransactionMatchFinder::MatchPrecise:
        addTransaction(importedTransaction);
        qDebug() << "Detected as match to transaction" << matchedTransaction.id();
        matcher.match(matchedTransaction, matchedSplit, importedTransaction, importedSplit, true);
        d->transactionsMatched++;
        break;
    }
}

bool MyMoneyStatementReader::confirmAndMatchScheduledTransaction(MyMoneySchedule schedule,
                                                                 MyMoneySplit matchedSplit,
                                                                 const MyMoneyTransaction& importedTransaction,
                                                                 const MyMoneySplit& importedSplit)
{
    const auto file = MyMoneyFile::instance();

    if (askUserToEnterScheduleForMatching(schedule, importedSplit, importedTransaction)) {
        const auto origDueDate = schedule.nextDueDate();

        MyMoneyTransaction t = MyMoneyFile::instance()->scheduledTransaction(schedule, AccountBalanceCache());

        // since the previous call returns a transaction with a
        // cleared id and date, the date will be set based on the
        // date from the imported transaction.
        t.setPostDate(importedTransaction.postDate());

        // in case the amounts of the scheduled transaction and the
        // imported transaction differ, we need to update the amount
        // using the transaction editor.
        if (matchedSplit.shares() != importedSplit.shares() && !schedule.isFixed()) {
            matchedSplit.setShares(importedSplit.shares());
            matchedSplit.setValue(importedSplit.value());
            t.modifySplit(matchedSplit);
            // don't forget to update the counter split
            if (t.splitCount() == 2) {
                for (const auto& split : t.splits()) {
                    if (split.id().compare(matchedSplit.id())) {
                        auto newSplit(split);
                        newSplit.setShares(-matchedSplit.shares());
                        newSplit.setValue(-matchedSplit.value());
                        t.modifySplit(newSplit);
                        break;
                    }
                }
            } else {
                file->updateVAT(t);
            }
        }

        MyMoneyFileTransaction ft;
        try {
            file->addTransaction(t);

            // we should not need this because addTransaction() does
            // update the data, but we want to stay on the safe side
            if (!t.id().isEmpty()) {
                t = MyMoneyFile::instance()->transaction(t.id());
                schedule.setLastPayment(t.postDate());
            }

            // in case the next due date is invalid, the schedule is finished
            // we mark it as such by setting the next due date to one day past the end
            QDate nextDueDate = schedule.nextPayment(origDueDate);
            if (!nextDueDate.isValid()) {
                schedule.setNextDueDate(schedule.endDate().addDays(1));
            } else {
                schedule.setNextDueDate(nextDueDate);
            }
            MyMoneyFile::instance()->modifySchedule(schedule);

            // now match the two transactions
            TransactionMatcher matcher;
            matcher.match(t, matchedSplit, importedTransaction, importedSplit);
            d->transactionsMatched++;

            ft.commit();

        } catch (const MyMoneyException& e) {
            QWidget* parent = QApplication::activeWindow();
            KMessageBox::detailedError(parent, i18n("Unable to enter scheduled transaction '%1'", schedule.name()), e.what());
        }

        // The user accepted this proposal, even if entering it failed.
        return true;
    }
    return false;
}

void MyMoneyStatementReader::addTransaction(MyMoneyTransaction& transaction)
{
    MyMoneyFile* file = MyMoneyFile::instance();

    file->addTransaction(transaction);
    d->transactionsAdded++;
}

namespace {
/// A split for another account, which hasn't been found in the import of that account
struct OpenTransfer {
    QString transactionId;
    QString splitId;
    QString accountId;
    MyMoneyMoney shares;
    QString originSplitId;
    QString originAccountId;
    MyMoneyMoney originShares;
    QString commodity;
    QDate date;
    bool plain;
};

/**
 * Returns the split of the account into which @a transaction was imported, or an empty one if that is unknown.
 * A split joined with a transfer has got its bank id from there, so it is marked and doesn't tell where the
 * transaction came from. isMatched() can't be used for this, as it is reset when the match is accepted. If more
 * than one unmarked split has a bank id, e.g. after matching by hand, the origin is unknown.
 */
MyMoneySplit originSplit(const MyMoneyTransaction& transaction)
{
    MyMoneySplit origin;
    int count = 0;
    const auto splits = transaction.splits();
    for (const auto& split : splits) {
        if (!split.bankID().isEmpty() && split.value("kmm-joined-transfer").isEmpty()) {
            origin = split;
            ++count;
        }
    }
    return count == 1 ? origin : MyMoneySplit();
}

QVector<OpenTransfer> openTransfers(const MyMoneyTransaction& transaction)
{
    QVector<OpenTransfer> result;
    const auto file = MyMoneyFile::instance();
    const auto origin = originSplit(transaction);
    if (origin.accountId().isEmpty() || !transaction.isImported() || file->referencesClosedAccount(transaction))
        return result;

    const auto splits = transaction.splits();
    for (const auto& split : splits) {
        if (!split.bankID().isEmpty() || split.isMatched() || split.shares().isZero() || split.accountId() == origin.accountId())
            continue;
        if (!file->account(split.accountId()).isAssetLiability())
            continue;
        result.append({transaction.id(),
                       split.id(),
                       split.accountId(),
                       split.shares(),
                       origin.id(),
                       origin.accountId(),
                       origin.shares(),
                       transaction.commodity(),
                       transaction.postDate(),
                       splits.count() == 2});
    }
    return result;
}

/// @return true if @a transfer can be matched with the open split of @a other, which must be a plain transfer to be removed
bool canReplace(const OpenTransfer& transfer, const OpenTransfer& other)
{
    return transfer.plain && transfer.originShares == other.shares;
}

bool canBePair(const OpenTransfer& imported, const OpenTransfer& earlier, int matchWindow)
{
    return imported.originAccountId == earlier.accountId && imported.accountId == earlier.originAccountId && imported.shares == -earlier.shares
        && imported.commodity == earlier.commodity && qAbs(imported.date.daysTo(earlier.date)) <= matchWindow
        && (canReplace(imported, earlier) || canReplace(earlier, imported));
}

/**
 * Finds as many pairs as possible in the two lists, which are sorted by date, and of those the ones with the
 * closest dates. Taking the closest pair first could leave entries alone, which have a partner.
 */
QVector<QPair<int, int>> findPairs(const QVector<OpenTransfer>& imported, const QVector<OpenTransfer>& earlier, int matchWindow)
{
    using Score = QPair<int, qint64>; // number of pairs, negated days between them
    const int rows = static_cast<int>(imported.count());
    const int columns = static_cast<int>(earlier.count());

    // best[row][column] is the best score for the entries from there on
    QVector<QVector<Score>> best(rows + 1, QVector<Score>(columns + 1, Score(0, 0)));
    const auto scoreAsPair = [&](int row, int column) {
        const auto& next = best.at(row + 1).at(column + 1);
        return Score(next.first + 1, next.second - qAbs(imported.at(row).date.daysTo(earlier.at(column).date)));
    };
    for (int row = rows - 1; row >= 0; --row) {
        for (int column = columns - 1; column >= 0; --column) {
            auto score = qMax(best.at(row + 1).at(column), best.at(row).at(column + 1));
            if (canBePair(imported.at(row), earlier.at(column), matchWindow))
                score = qMax(score, scoreAsPair(row, column));
            best[row][column] = score;
        }
    }

    QVector<QPair<int, int>> pairs;
    int row = 0;
    int column = 0;
    while (row < rows && column < columns) {
        const auto& score = best.at(row).at(column);
        if (canBePair(imported.at(row), earlier.at(column), matchWindow) && score == scoreAsPair(row, column)) {
            pairs.append(qMakePair(row, column));
            ++row;
            ++column;
        } else if (score == best.at(row + 1).at(column)) {
            ++row;
        } else {
            ++column;
        }
    }
    return pairs;
}
}

void MyMoneyStatementReader::matchTransfersInSplit(const MyMoneyTransaction& transaction, const MyMoneySplit& accountSplit)
{
    const auto file = MyMoneyFile::instance();
    const auto postDate = transaction.postDate();
    const auto matchWindow = KMyMoneySettings::matchInterval();

    const auto splits = file->transaction(transaction.id()).splits();
    for (const auto& split : splits) {
        if (split.accountId() == accountSplit.accountId() || !file->account(split.accountId()).isAssetLiability())
            continue;

        MyMoneyTransactionFilter filter(split.accountId());
        filter.setDateFilter(postDate.addDays(-matchWindow), postDate.addDays(matchWindow));
        QList<MyMoneyTransaction> candidates;
        file->transactionList(candidates, filter);

        MyMoneyTransaction transfer;
        MyMoneySplit transferSplit;
        qint64 closest = matchWindow + 1;
        for (const auto& candidate : std::as_const(candidates)) {
            if (candidate.id() == transaction.id() || !candidate.isImported() || candidate.splitCount() != 2)
                continue;

            const auto candidateSplits = candidate.splits();
            const bool isFirst = candidateSplits.at(0).accountId() == split.accountId();
            const auto& ownSide = candidateSplits.at(isFirst ? 0 : 1);
            const auto& otherSide = candidateSplits.at(isFirst ? 1 : 0);

            // only the side of the other account has been imported, the side of this account is still open
            if (ownSide.bankID().isEmpty() || !otherSide.bankID().isEmpty() || ownSide.isMatched() || otherSide.isMatched())
                continue;
            if (otherSide.accountId() != accountSplit.accountId() || ownSide.shares() != split.shares() || otherSide.shares() != -split.shares())
                continue;
            if (!ownSide.payeeId().isEmpty() && !split.payeeId().isEmpty() && ownSide.payeeId() != split.payeeId())
                continue;
            if (file->referencesClosedAccount(candidate))
                continue;

            const auto distance = qAbs(candidate.postDate().daysTo(postDate));
            if (distance < closest) {
                closest = distance;
                transfer = candidate;
                transferSplit = ownSide;
            }
        }
        if (transfer.id().isEmpty())
            continue;

        const auto target = file->transaction(transaction.id());
        matchTransferToSplit(target, target.splitById(split.id()), transfer, transferSplit);
    }
}

bool MyMoneyStatementReader::matchTransferImportedLater(MyMoneyTransaction& transfer, const MyMoneySplit& transferSplit)
{
    if (transfer.splitCount() != 2)
        return false;

    const auto file = MyMoneyFile::instance();
    const auto transferSplits = transfer.splits();
    const auto& otherSide = transferSplits.at(transferSplits.at(0).accountId() == transferSplit.accountId() ? 1 : 0);
    if (!file->account(otherSide.accountId()).isAssetLiability() || otherSide.shares() != -transferSplit.shares())
        return false;

    const auto postDate = transfer.postDate();
    const auto matchWindow = KMyMoneySettings::matchInterval();
    MyMoneyTransactionFilter filter(transferSplit.accountId());
    filter.setDateFilter(postDate.addDays(-matchWindow), postDate.addDays(matchWindow));
    QList<MyMoneyTransaction> candidates;
    file->transactionList(candidates, filter);

    MyMoneyTransaction target;
    MyMoneySplit targetSplit;
    qint64 closest = matchWindow + 1;
    for (const auto& candidate : std::as_const(candidates)) {
        const auto splits = candidate.splits();
        const bool fromOtherAccount = candidate.isImported() && originSplit(candidate).accountId() == otherSide.accountId();

        for (const auto& split : splits) {
            if (split.accountId() != transferSplit.accountId() || split.shares() != transferSplit.shares())
                continue;
            // look at all candidates, as the transfer could have been matched to a later one in a previous import
            if (!split.bankID().isEmpty() && split.bankID() == transferSplit.bankID()) {
                d->transactionsDuplicate++;
                return true;
            }
            if (!fromOtherAccount || !split.bankID().isEmpty() || split.isMatched())
                continue;
            if (!split.payeeId().isEmpty() && !transferSplit.payeeId().isEmpty() && split.payeeId() != transferSplit.payeeId())
                continue;
            if (file->referencesClosedAccount(candidate))
                continue;

            const auto distance = qAbs(candidate.postDate().daysTo(postDate));
            if (distance < closest) {
                closest = distance;
                target = candidate;
                targetSplit = split;
            }
        }
    }
    if (target.id().isEmpty())
        return false;

    if (target.splitCount() == 2) {
        // a plain transfer needs no special care
        handleMatchingOfExistingTransaction(target, targetSplit, transfer, transferSplit, TransactionMatchFinder::MatchImprecise);
    } else {
        addTransaction(transfer);
        matchTransferToSplit(target, targetSplit, transfer, transferSplit);
    }
    return true;
}

void MyMoneyStatementReader::matchTransferToSplit(MyMoneyTransaction splitTransaction,
                                                  MyMoneySplit split,
                                                  const MyMoneyTransaction& transfer,
                                                  const MyMoneySplit& transferSplit)
{
    const auto file = MyMoneyFile::instance();
    const auto postDate = splitTransaction.postDate();

    TransactionMatcher matcher;
    matcher.match(splitTransaction, split, transfer, transferSplit, true);
    d->transactionsMatched++;

    // keep the split transaction as it has all the details, but take over what is only known to the transfer.
    // This is done after matching, so that unmatching restores the state.
    auto matched = file->transaction(splitTransaction.id());
    auto matchedSplit = matched.splitById(split.id());
    matchedSplit.setValue("kmm-joined-transfer", QStringLiteral("yes"));
    if (split.number().isEmpty())
        matchedSplit.setNumber(transferSplit.number());
    if (split.reconcileFlag() == eMyMoney::Split::State::NotReconciled && transferSplit.reconcileFlag() != eMyMoney::Split::State::NotReconciled) {
        matchedSplit.setReconcileFlag(transferSplit.reconcileFlag());
        matchedSplit.setReconcileDate(transferSplit.reconcileDate());
    }
    matched.modifySplit(matchedSplit);

    // the matcher uses the date of the transfer, which must not move the other splits
    matched.setPostDate(postDate);
    file->modifyTransaction(matched);
}

void MyMoneyStatementReader::matchRemainingTransfers()
{
    const auto file = MyMoneyFile::instance();
    const auto matchWindow = KMyMoneySettings::matchInterval();

    // only transfers between the same accounts with the same amount can be pairs
    QMap<QString, QVector<OpenTransfer>> groups;
    for (const auto& id : std::as_const(d->transactionsWithSplits)) {
        const auto transfers = openTransfers(file->transaction(id));
        for (const auto& transfer : transfers)
            groups[QStringList({transfer.originAccountId, transfer.accountId, transfer.shares.reduce().toString()}).join(QLatin1Char('|'))].append(transfer);
    }

    const auto byDate = [](const OpenTransfer& left, const OpenTransfer& right) {
        return left.date < right.date;
    };
    // the days for which the transactions of an account are of interest
    QMap<QString, QPair<QDate, QDate>> dateRanges;
    for (const auto& group : std::as_const(groups)) {
        for (const auto& transfer : group) {
            auto& range = dateRanges[transfer.originAccountId];
            if (!range.first.isValid() || transfer.date < range.first)
                range.first = transfer.date;
            if (!range.second.isValid() || transfer.date > range.second)
                range.second = transfer.date;
        }
    }
    // reading the transactions of an account is slow, so keep them until a match changes some
    QMap<QString, QMap<QString, MyMoneyTransaction>> accountTransactions;

    for (auto group : std::as_const(groups)) {
        std::stable_sort(group.begin(), group.end(), byDate);

        const auto accountId = group.constFirst().originAccountId;
        if (!accountTransactions.contains(accountId)) {
            const auto range = dateRanges.value(accountId);
            MyMoneyTransactionFilter filter(accountId);
            filter.setDateFilter(range.first.addDays(-matchWindow), range.second.addDays(matchWindow));
            QList<MyMoneyTransaction> listed;
            file->transactionList(listed, filter);

            // a transaction is listed for each of its splits
            auto& byId = accountTransactions[accountId];
            for (const auto& transaction : std::as_const(listed))
                byId.insert(transaction.id(), transaction);
        }

        const auto firstDate = group.constFirst().date.addDays(-matchWindow);
        const auto lastDate = group.constLast().date.addDays(matchWindow);
        QMap<QString, MyMoneyTransaction> transactions;
        for (const auto& transaction : std::as_const(accountTransactions[accountId])) {
            if (transaction.postDate() >= firstDate && transaction.postDate() <= lastDate)
                transactions.insert(transaction.id(), transaction);
        }

        QMap<QPair<QString, QString>, int> timesImported;
        for (const auto& transaction : std::as_const(transactions)) {
            const auto splits = transaction.splits();
            for (const auto& split : splits) {
                if (!split.bankID().isEmpty())
                    ++timesImported[qMakePair(split.accountId(), split.bankID())];
            }
        }
        // a repeated import must not take the place of another transfer
        const auto importedTwice = [&](const OpenTransfer& transfer) {
            const auto bankId = transactions.value(transfer.transactionId).splitById(transfer.originSplitId).bankID();
            return timesImported.value(qMakePair(transfer.originAccountId, bankId)) > 1;
        };

        QVector<OpenTransfer> imported;
        for (const auto& transfer : std::as_const(group)) {
            if (transactions.contains(transfer.transactionId) && !importedTwice(transfer))
                imported.append(transfer);
        }
        QVector<OpenTransfer> earlier;
        for (const auto& transaction : std::as_const(transactions)) {
            const auto transfers = openTransfers(transaction);
            for (const auto& transfer : transfers) {
                if (transfer.accountId == accountId && transfer.originAccountId == group.constFirst().accountId && transfer.shares == -group.constFirst().shares
                    && !importedTwice(transfer))
                    earlier.append(transfer);
            }
        }
        std::stable_sort(earlier.begin(), earlier.end(), byDate);

        const auto pairs = findPairs(imported, earlier, matchWindow);
        // matching changes transactions, so they need to be read again
        if (!pairs.isEmpty())
            accountTransactions.clear();
        for (const auto& pair : pairs) {
            const auto& newer = imported.at(pair.first);
            const auto& older = earlier.at(pair.second);
            // a split transaction has all the details and must remain, of two plain transfers the earlier one does
            const bool keepOlder = canReplace(newer, older);
            const auto& kept = keepOlder ? older : newer;
            const auto& removed = keepOlder ? newer : older;

            const auto transfer = file->transaction(removed.transactionId);
            const auto transferSplit = transfer.splitById(removed.originSplitId);
            const auto target = file->transaction(kept.transactionId);
            matchTransferToSplit(target, target.splitById(kept.splitId), transfer, transferSplit);

            // each account keeps its own payee
            auto matched = file->transaction(kept.transactionId);
            auto matchedSplit = matched.splitById(kept.splitId);
            if (!transferSplit.payeeId().isEmpty() && matchedSplit.payeeId() != transferSplit.payeeId()) {
                matchedSplit.setValue("kmm-orig-payee", matchedSplit.payeeId(), QStringLiteral("\xff\xff\xff\xff"));
                matchedSplit.setPayeeId(transferSplit.payeeId());
                matched.modifySplit(matchedSplit);
            }
            // like other plain transfers, use the date of the side imported later
            if (newer.plain && older.plain)
                matched.setPostDate(newer.date);
            file->modifyTransaction(matched);
        }
    }
}

bool MyMoneyStatementReader::askUserToEnterScheduleForMatching(const MyMoneySchedule& matchedSchedule,
                                                               const MyMoneySplit& importedSplit,
                                                               const MyMoneyTransaction& importedTransaction) const
{
    QString scheduleName = matchedSchedule.name();
    int currencyDenom = d->m_account.fraction(MyMoneyFile::instance()->currency(d->m_account.currencyId()));
    QString splitValue = importedSplit.value().formatMoney(currencyDenom);
    QString payeeName = MyMoneyFile::instance()->payee(importedSplit.payeeId()).name();

    QString questionMsg = i18n(
        "KMyMoney has found a scheduled transaction which matches an imported transaction.<br/>"
        "Schedule name: <b>%1</b><br/>"
        "Transaction: <i>%2 %3</i><br/>"
        "Do you want KMyMoney to enter this schedule now so that the transaction can be matched?",
        scheduleName,
        splitValue,
        payeeName);

    // check that dates are within user's setting
    const auto gap = static_cast<int>(qAbs(matchedSchedule.transaction().postDate().toJulianDay() - importedTransaction.postDate().toJulianDay()));
    if (gap > KMyMoneySettings::matchInterval())
        questionMsg = i18np(
            "KMyMoney has found a scheduled transaction which matches an imported transaction.<br/>"
            "Schedule name: <b>%2</b><br/>"
            "Transaction: <i>%3 %4</i><br/>"
            "The transaction dates are one day apart.<br/>"
            "Do you want KMyMoney to enter this schedule now so that the transaction can be matched?",
            "KMyMoney has found a scheduled transaction which matches an imported transaction.<br/>"
            "Schedule name: <b>%2</b><br/>"
            "Transaction: <i>%3 %4</i><br/>"
            "The transaction dates are %1 days apart.<br/>"
            "Do you want KMyMoney to enter this schedule now so that the transaction can be matched?",
            gap,
            scheduleName,
            splitValue,
            payeeName);

    const int userAnswer = KMessageBox::questionTwoActions(nullptr,
                                                           QLatin1String("<html>") + questionMsg + QLatin1String("</html>"),
                                                           i18n("Schedule found"),
                                                           KMMYesNo::yes(),
                                                           KMMYesNo::no());

    return (userAnswer == KMessageBox::PrimaryAction);
}

void MyMoneyStatementReader::slotNewAccount(const MyMoneyAccount& acc)
{
    auto newAcc = acc;
    NewAccountWizard::Wizard::newAccount(newAcc);
}

void MyMoneyStatementReader::clearImportResults()
{
    globalStatementModel()->clearModelItems();
}

StatementModel* MyMoneyStatementReader::importResultsModel()
{
    return globalStatementModel();
}
