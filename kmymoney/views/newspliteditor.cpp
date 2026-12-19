/*
    SPDX-FileCopyrightText: 2016-2024 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "newspliteditor.h"
#include "config-kmymoney.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QAction>
#include <QCompleter>
#include <QConcatenateTablesProxyModel>
#include <QDate>
#include <QDebug>
#include <QHeaderView>
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QTreeView>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KLocalizedString>

// ----------------------------------------------------------------------------
// Project Includes

#include "accountcreator.h"
#include "accountsmodel.h"
#include "costcentermodel.h"
#include "creditdebitedit.h"
#include "exchangeratetooltip.h"
#include "icons.h"
#include "journalmodel.h"
#include "kcurrencycalculator.h"
#include "kmymoneyaccountcombo.h"
#include "kmymoneysettings.h"
#include "kmymoneyutils.h"
#include "menuenums.h"
#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneysecurity.h"
#include "payeecreator.h"
#include "payeesmodel.h"
#include "securitiesmodel.h"
#include "splitmodel.h"
#include "splitview.h"
#include "taborder.h"
#include "tagcreator.h"
#include "tagsmodel.h"
#include "transactioneditorbase.h"
#include "widgethintframe.h"

#include "ui_newspliteditor.h"

using namespace Icons;

struct NewSplitEditor::Private {
    Q_DISABLE_COPY_MOVE(Private)

    Private(NewSplitEditor* parent)
        : q(parent)
        , ui(new Ui_NewSplitEditor)
        , tabOrderUi(nullptr)
        , accountsModel(new AccountNamesFilterProxyModel(parent))
        , payeesModel(new QSortFilterProxyModel(parent))
        , costCenterModel(new QSortFilterProxyModel(parent))
        , splitModel(nullptr)
        , baseEditor(nullptr)
        , accepted(false)
        , costCenterRequired(false)
        , showValuesInverted(false)
        , loadingSplit(false)
        , isIncomeExpense(false)
        , readOnly(false)
        , protectClosedAccount(false)
        , postDate(QDate::currentDate())
        , frameCollection(nullptr)
        , currencyCalculator(q->MyMoneyFactory::create<KCurrencyCalculator>())
        , m_tabOrder(QLatin1String("splitTransactionEditor"),
                     QStringList{
                         QLatin1String("creditDebitEdit"),
                         QLatin1String("payeeEdit"),
                         QLatin1String("numberEdit"),
                         QLatin1String("accountCombo"),
                         QLatin1String("costCenterCombo"),
                         QLatin1String("tagContainer"),
                         QLatin1String("memoEdit"),
                         QLatin1String("enterButton"),
                         QLatin1String("cancelButton"),
                     })
    {
        accountsModel->setObjectName("AccountNamesFilterProxyModel");
        costCenterModel->setObjectName("SortedCostCenterModel");
        payeesModel->setObjectName("SortedPayeesModel");

        costCenterModel->setSortLocaleAware(true);
        costCenterModel->setSortCaseSensitivity(Qt::CaseInsensitive);

        payeesModel->setSortLocaleAware(true);
        payeesModel->setSortCaseSensitivity(Qt::CaseInsensitive);
    }

    ~Private()
    {
        delete ui;
        delete tabOrderUi;
    }

    bool checkForValidSplit(bool doUserInteraction = true);

    bool costCenterChanged(int costCenterIndex);
    bool categoryChanged(const QString& accountId);
    bool numberChanged(const QString& newNumber);
    bool amountChanged();
    void updateRateToolTip();
    void createCategory();
    void createPayee();
    void createTag();
    void setInitialFocus();

    bool needCreatePayee(QComboBox* comboBox) const;
    void createPayee(QComboBox* comboBox);

    NewSplitEditor* q;
    Ui_NewSplitEditor* ui;
    Ui_NewSplitEditor* tabOrderUi;
    AccountNamesFilterProxyModel* accountsModel;
    QSortFilterProxyModel* payeesModel;
    QSortFilterProxyModel* costCenterModel;
    SplitModel* splitModel;
    TransactionEditorBase* baseEditor;
    bool accepted;
    bool costCenterRequired;
    bool showValuesInverted;
    bool loadingSplit;
    bool isIncomeExpense;
    bool readOnly;
    bool protectClosedAccount;
    MyMoneyAccount counterAccount;
    MyMoneyAccount category;
    MyMoneySecurity commodity;
    MyMoneyMoney value;
    MyMoneyMoney shares;
    QDate postDate;
    WidgetHintFrameCollection* frameCollection;
    KCurrencyCalculator* currencyCalculator;
    TabOrder m_tabOrder;
};

bool NewSplitEditor::Private::checkForValidSplit(bool doUserInteraction)
{
    QStringList infos;
    bool rc = true;
    if (!costCenterChanged(ui->costCenterCombo->currentIndex())) {
        infos << ui->costCenterCombo->toolTip();
        rc = false;
    }

    if (!categoryChanged(ui->accountCombo->getSelected())) {
        infos << ui->accountCombo->toolTip();
        rc = false;
    }

    if (doUserInteraction) {
        /// @todo add dialog here that shows the @a infos
    }
    return rc;
}

bool NewSplitEditor::Private::costCenterChanged(int costCenterIndex)
{
    bool rc = true;
    WidgetHintFrame::hide(ui->costCenterCombo,
                          i18nc("@info:tooltip costcenter combo in split editor", "The cost center this transaction should be assigned to."));
    if (costCenterIndex != -1) {
#ifndef ENABLE_COSTCENTER
        if (costCenterRequired) {
            // in case the cost center widgets are disabled by default, we still need
            // to make them available when we need them due to data found in the engine
            ui->costCenterCombo->show();
            ui->costCenterLabel->show();
        }
#endif
        if (costCenterRequired && ui->costCenterCombo->currentText().isEmpty()) {
            WidgetHintFrame::show(
                ui->costCenterCombo,
                i18nc("@info:tooltip costcenter combo in split editor", "A cost center assignment is required for a transaction in the selected category."));
            rc = false;
        }
    }
    return rc;
}

bool NewSplitEditor::Private::categoryChanged(const QString& accountId)
{
    bool rc = true;
    isIncomeExpense = false;
    WidgetHintFrame::hide(ui->accountCombo, i18nc("@info:tooltip category combo in split editor", "The category this split should be assigned to."));
    if (!accountId.isEmpty()) {
        try {
            const auto account = MyMoneyFile::instance()->account(accountId);
            const bool isCategory = account.isIncomeExpense();
            ui->costCenterCombo->setEnabled(isCategory);
            ui->costCenterLabel->setEnabled(isCategory);
            ui->numberEdit->setDisabled(isCategory);
            ui->numberLabel->setDisabled(isCategory);

            if (isCategory) {
                ui->numberEdit->clear();
            } else {
                numberChanged(ui->numberEdit->text());
            }

            const auto accountIdx = MyMoneyFile::instance()->accountsModel()->indexById(accountId);
            const auto currencyId = accountIdx.data(eMyMoney::Model::AccountCurrencyIdRole).toString();
            const auto currency = MyMoneyFile::instance()->currenciesModel()->itemById(currencyId);

            // in case the commodity changes, we need to update the shares part
            if (currency.id() != ui->creditDebitEdit->sharesCommodity().id()) {
                ui->creditDebitEdit->setSharesCommodity(currency);
                const auto sharesAmount = ui->creditDebitEdit->value();
                ui->creditDebitEdit->setShares(sharesAmount);
                // switch to value display so that we show the transaction commodity
                // for single currency data entry this does not have an effect
                ui->creditDebitEdit->setDisplayState(MultiCurrencyEdit::DisplayValue);

                if (!sharesAmount.isZero()) {
                    if (baseEditor) {
                        baseEditor->updateConversionRate(ui->creditDebitEdit);
                    } else {
                        currencyCalculator->updateConversion(ui->creditDebitEdit, postDate);
                    }
                }
            }

            costCenterRequired = account.isCostCenterRequired();
            rc &= costCenterChanged(ui->costCenterCombo->currentIndex());

        } catch (MyMoneyException&) {
            qDebug() << "Ooops: invalid account id" << accountId << "in" << Q_FUNC_INFO;
        }
    } else {
        WidgetHintFrame::show(ui->accountCombo, i18nc("@info:tooltip category combo in split editor", "A category assignment is required for a split."));
        rc = false;
    }
    updateRateToolTip();
    return rc;
}

bool NewSplitEditor::Private::numberChanged(const QString& newNumber)
{
    bool rc = true;
    WidgetHintFrame::hide(ui->numberEdit, i18n("The check number used for this transaction."));
    if (!newNumber.isEmpty()) {
        const auto model = MyMoneyFile::instance()->journalModel();
        const auto rows = model->rowCount();
        const auto accountId = ui->accountCombo->getSelected();
        for (int row = 0; row < rows; ++row) {
            const auto idx = model->index(row, 0);
            if (idx.data(eMyMoney::Model::JournalSplitAccountIdRole).toString() == accountId) {
                if (idx.data(eMyMoney::Model::JournalSplitNumberRole).toString() == newNumber) {
                    WidgetHintFrame::show(ui->numberEdit, i18n("The check number <b>%1</b> has already been used in this account.", newNumber));
                    rc = false;
                    break;
                }
            }
        }
    }
    return rc;
}

bool NewSplitEditor::Private::amountChanged()
{
    // bypass a simple reverse in sign because the exchange rate does not change
    if ((shares != -ui->creditDebitEdit->shares()) || (value != -ui->creditDebitEdit->value())) {
        // and if there is no real change, don't call the currency calculator
        if ((shares != ui->creditDebitEdit->shares()) || (value != ui->creditDebitEdit->value())) {
            currencyCalculator->updateConversion(ui->creditDebitEdit, postDate);
            shares = ui->creditDebitEdit->shares();
            value = ui->creditDebitEdit->value();
        }
    } else {
        shares = -shares;
        value = -value;
    }
    updateRateToolTip();
    return true;
}

// Tells in the tooltip of the amount how its exchange rate relates to the price list,
// but keeps the one of a protected widget.
void NewSplitEditor::Private::updateRateToolTip()
{
    if (!protectClosedAccount) {
        ui->creditDebitEdit->setToolTip(exchangeRateToolTip(ui->creditDebitEdit, postDate));
    }
}

void NewSplitEditor::Private::createCategory()
{
    // delay the execution of this code for 150ms so
    // that a click on the cancel or enter button has
    // a chance to be executed before.
    auto creator = new AccountCreator(q);
    creator->setComboBox(ui->accountCombo);
    creator->addButton(ui->cancelButton);
    creator->addButton(ui->enterButton);
    creator->setAccountType(eMyMoney::Account::Type::Expense);
    if (ui->creditDebitEdit->haveValue() && ui->creditDebitEdit->value().isPositive()) {
        creator->setAccountType(eMyMoney::Account::Type::Income);
    }
    creator->createAccount();
}

void NewSplitEditor::Private::createPayee()
{
    auto creator = new PayeeCreator(q);
    creator->setComboBox(ui->payeeEdit);
    creator->addButton(ui->cancelButton);
    creator->addButton(ui->enterButton);
    creator->createPayee();
}

void NewSplitEditor::Private::createTag()
{
    auto creator = new TagCreator(q);
    creator->setTagContainer(ui->tagContainer);
    creator->addButton(ui->cancelButton);
    creator->addButton(ui->enterButton);
    creator->createTag();
}

void NewSplitEditor::Private::setInitialFocus()
{
    const auto widget = m_tabOrder.initialFocusWidget(frameCollection);
    if (widget) {
        QMetaObject::invokeMethod(widget, "setFocus", Qt::QueuedConnection);
    }
}

bool NewSplitEditor::Private::needCreatePayee(QComboBox* comboBox) const
{
    if (comboBox != nullptr) {
        // set case sensitivity so that a payee with the same spelling
        // but different case can be created and is not found by accident
        // inside the Qt logic (see QComboBoxPrivate::_q_editingFinished())
        comboBox->completer()->setCaseSensitivity(Qt::CaseSensitive);
        if (!comboBox->currentText().isEmpty()) {
            const auto index(comboBox->findText(comboBox->currentText()));
            if (index == -1) {
                return true;
            }
        }
    }
    return false;
}

void NewSplitEditor::Private::createPayee(QComboBox* comboBox)
{
    auto creator = new PayeeCreator(q);
    creator->setComboBox(comboBox);
    creator->addButton(ui->cancelButton);
    creator->addButton(ui->enterButton);
    creator->createPayee();
}

NewSplitEditor::NewSplitEditor(QWidget* parent, const MyMoneySecurity& commodity, const QString& counterAccountId)
    : QWidget(parent)
    , MyMoneyFactory(this)
    , d(new Private(this))
{
    d->commodity = commodity;
    auto const file = MyMoneyFile::instance();
    auto ledgerView = qobject_cast<SplitView*>(parent->parentWidget());
    Q_ASSERT(ledgerView != nullptr);
    d->splitModel = qobject_cast<SplitModel*>(ledgerView->model());

    auto const model = MyMoneyFile::instance()->accountsModel();
    d->counterAccount = model->itemById(counterAccountId);

    d->ui->setupUi(this);
    d->ui->enterButton->setIcon(Icons::get(Icon::DialogOK));
    d->ui->cancelButton->setIcon(Icons::get(Icon::DialogCancel));
    const auto& action = pActions[eMenu::Action::EditTabOrder];
    d->ui->editTabOrderButton->setText(action->text());
    d->ui->editTabOrderButton->setIcon(action->icon());
    connect(d->ui->editTabOrderButton, &QToolButton::clicked, action, [&]() {
        pActions[eMenu::Action::EditTabOrder]->setDisabled(true);
        d->ui->editTabOrderButton->setDisabled(true);
        TabOrderDialog::createAndExec(this);
        d->ui->editTabOrderButton->setEnabled(true);
        pActions[eMenu::Action::EditTabOrder]->setEnabled(true);
    });

    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Window);

    auto concatModel = new QConcatenateTablesProxyModel(parent);
    concatModel->addSourceModel(file->payeesModel()->emptyPayee());
    concatModel->addSourceModel(file->payeesModel());
    d->payeesModel->setSortRole(Qt::DisplayRole);
    d->payeesModel->setSourceModel(concatModel);
    d->payeesModel->sort(0);

    d->ui->payeeEdit->setEditable(true);
    d->ui->payeeEdit->lineEdit()->setClearButtonEnabled(true);
    d->ui->payeeEdit->setModel(d->payeesModel);
    d->ui->payeeEdit->setModelColumn(0);
    d->ui->payeeEdit->completer()->setCompletionMode(QCompleter::PopupCompletion);
    d->ui->payeeEdit->completer()->setFilterMode(Qt::MatchContains);

    d->accountsModel->addAccountGroup(QVector<eMyMoney::Account::Type>{
        eMyMoney::Account::Type::Asset,
        eMyMoney::Account::Type::Liability,
        eMyMoney::Account::Type::Income,
        eMyMoney::Account::Type::Expense,
        eMyMoney::Account::Type::Equity,
    });
    d->accountsModel->setHideEquityAccounts(false);
    d->accountsModel->setHideZeroBalancedEquityAccounts(false);
    d->accountsModel->setHideZeroBalancedAccounts(false);
    d->accountsModel->setShowAllEntries(KMyMoneySettings::showAllAccounts());
    d->accountsModel->setSourceModel(model);
    d->accountsModel->sort(AccountsModel::Column::AccountName);
    d->ui->accountCombo->setModel(d->accountsModel);
    d->ui->accountCombo->setSplitActionVisible(false);

    d->ui->tagContainer->setModel(file->tagsModel()->modelWithEmptyItem());

    d->costCenterModel->setSortRole(Qt::DisplayRole);
    d->costCenterModel->setSourceModel(MyMoneyFile::instance()->costCenterModel());
    d->costCenterModel->sort(AccountsModel::Column::AccountName);

    d->ui->costCenterCombo->setEditable(true);
    d->ui->costCenterCombo->setModel(d->costCenterModel);
    d->ui->costCenterCombo->setModelColumn(0);
    d->ui->costCenterCombo->completer()->setFilterMode(Qt::MatchContains);

#ifndef ENABLE_COSTCENTER
    d->ui->costCenterCombo->hide();
    d->ui->costCenterLabel->hide();
#endif

    d->frameCollection = new WidgetHintFrameCollection(this);
    d->frameCollection->addFrame(new WidgetHintFrame(d->ui->costCenterCombo));
    d->frameCollection->addFrame(new WidgetHintFrame(d->ui->accountCombo));
    d->frameCollection->addFrame(new WidgetHintFrame(d->ui->numberEdit, WidgetHintFrame::Warning));
    d->frameCollection->addWidget(d->ui->enterButton);

    d->ui->creditDebitEdit->setAllowEmpty(true);
    d->ui->creditDebitEdit->setCommodity(commodity);

    connect(d->ui->numberEdit, &QLineEdit::textChanged, this, [&](const QString& txt) {
        d->numberChanged(txt);
    });

    // make sure that there is no selection left in the background
    // in case there is no text in the edit field
    connect(d->ui->payeeEdit->lineEdit(), &QLineEdit::textEdited, this, [&](const QString& txt) {
        if (txt.isEmpty()) {
            d->ui->payeeEdit->setCurrentIndex(-1);
        }
    });

    connect(
        d->ui->payeeEdit->lineEdit(),
        &QLineEdit::textEdited,
        this,
        [&](const QString& txt) {
            if (!txt.isEmpty()) {
                // when the user types something, select the first entry in the popup
                const auto view = d->ui->payeeEdit->completer()->popup();
                const auto viewsModel = view->model();
                // prevent that setting the current index propagates the full
                // name into the edit widget
                QSignalBlocker blocker(view->selectionModel());
                view->setCurrentIndex(viewsModel->index(0, 0));
            }
        },
        Qt::QueuedConnection);

    connect(d->ui->costCenterCombo, &QComboBox::currentIndexChanged, this, [&](int costCenterIndex) {
        d->costCenterChanged(costCenterIndex);
    });
    connect(d->ui->accountCombo, &KMyMoneyAccountCombo::accountSelected, this, [&](const QString& categoryId) {
        d->categoryChanged(categoryId);
    });
    connect(d->ui->creditDebitEdit, &CreditDebitEdit::amountChanged, this, [&]() {
        d->amountChanged();
    });

    connect(d->ui->cancelButton, &QToolButton::clicked, this, &NewSplitEditor::reject);
    connect(d->ui->enterButton, &QToolButton::clicked, this, &NewSplitEditor::acceptEdit);

    d->ui->accountCombo->installEventFilter(this);
    d->ui->payeeEdit->installEventFilter(this);
    d->ui->payeeEdit->completer()->popup()->installEventFilter(this);
    d->ui->memoEdit->installEventFilter(this);
    d->ui->tagContainer->tagCombo()->installEventFilter(this);
    d->ui->accountCombo->installEventFilter(this);
    d->ui->creditDebitEdit->installEventFilter(this);
    d->ui->editTabOrderButton->installEventFilter(this);

    // setup the tab order
    d->m_tabOrder.setWidget(this);

    // determine order of credit and debit edit widgets
    // based on their visual order in the ledger
    int creditColumn = SplitModel::Column::Payment;
    int debitColumn = SplitModel::Column::Deposit;

    QWidget* w(this);
    do {
        w = w->parentWidget();
        const auto v = qobject_cast<const QTableView*>(w);
        if (v) {
            creditColumn = v->horizontalHeader()->visualIndex(creditColumn);
            debitColumn = v->horizontalHeader()->visualIndex(debitColumn);
            break;
        }
    } while (w);

    // in case they are in the opposite order, we swap the edit widgets
    if (debitColumn < creditColumn) {
        d->ui->creditDebitEdit->swapCreditDebit();
    }

    d->setInitialFocus();
}

NewSplitEditor::~NewSplitEditor()
{
}

void NewSplitEditor::setAmountPlaceHolderText(const QAbstractItemModel* model)
{
    d->ui->creditDebitEdit->setPlaceholderText(model->headerData(SplitModel::Column::Payment, Qt::Horizontal).toString(),
                                               model->headerData(SplitModel::Column::Deposit, Qt::Horizontal).toString());
}

void NewSplitEditor::setPostDate(const QDate& date)
{
    d->postDate = date;
    d->updateRateToolTip();
}

void NewSplitEditor::setShowValuesInverted(bool inverse)
{
    d->showValuesInverted = inverse;
}

bool NewSplitEditor::showValuesInverted()
{
    return d->showValuesInverted;
}

bool NewSplitEditor::accepted() const
{
    return d->accepted;
}

void NewSplitEditor::acceptEdit()
{
    if (d->checkForValidSplit()) {
        d->accepted = true;
        Q_EMIT done();
    }
}

void NewSplitEditor::reject()
{
    Q_EMIT done();
}

void NewSplitEditor::keyPressEvent(QKeyEvent* event)
{
    auto processReturnKey = [&]() {
        if (d->ui->enterButton->isEnabled() && !d->readOnly) {
            d->ui->enterButton->setFocus();
            QMetaObject::invokeMethod(d->ui->enterButton, &QAbstractButton::click, Qt::QueuedConnection);
        } else {
            event->ignore();
        }
    };

    if (!event->modifiers() || (event->modifiers() & Qt::KeypadModifier && event->key() == Qt::Key_Enter)) {
        const auto widgetIsButton = (focusWidget() == d->ui->enterButton) || (focusWidget() == d->ui->cancelButton);
        const auto enterMovesBetweenFields = d->baseEditor && d->baseEditor->enterMovesBetweenFields();
        switch (event->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return:
            if (!enterMovesBetweenFields || widgetIsButton) {
                if (focusWidget() == d->ui->cancelButton) {
                    reject();
                } else {
                    processReturnKey();
                    return;
                }
            } else {
                focusNextPrevChild(true);
            }
            break;

        case Qt::Key_Escape:
            reject();
            // return immediately so that the dialog
            // remains to stay open
            return;

        default:
            event->ignore();
            return;
        }
    } else if (event->modifiers() == Qt::ShiftModifier) {
        // Shift+Enter stores the split
        switch (event->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return:
            processReturnKey();
            return;

        default:
            event->ignore();
            break;
        }
    }
    QWidget::keyPressEvent(event);
}

QString NewSplitEditor::accountId() const
{
    return d->ui->accountCombo->getSelected();
}

void NewSplitEditor::setAccountId(const QString& id)
{
    d->ui->accountCombo->clearEditText();
    d->ui->accountCombo->setSelected(id);
}

QString NewSplitEditor::memo() const
{
    return d->ui->memoEdit->toPlainText();
}

void NewSplitEditor::setMemo(const QString& memo)
{
    d->ui->memoEdit->setPlainText(memo);
}

MyMoneyMoney NewSplitEditor::shares() const
{
    return d->ui->creditDebitEdit->shares();
}

void NewSplitEditor::setShares(const MyMoneyMoney& amount)
{
    d->shares = amount;
    d->ui->creditDebitEdit->setShares(amount);
    d->updateRateToolTip();
    d->setInitialFocus();
}

MyMoneyMoney NewSplitEditor::value() const
{
    return d->ui->creditDebitEdit->value();
}

void NewSplitEditor::setValue(const MyMoneyMoney& amount)
{
    d->value = amount;
    d->ui->creditDebitEdit->setValue(amount);
    d->updateRateToolTip();
    d->setInitialFocus();
}

QString NewSplitEditor::costCenterId() const
{
    const int row = d->ui->costCenterCombo->currentIndex();
    QModelIndex index = d->ui->costCenterCombo->model()->index(row, 0);
    return d->ui->costCenterCombo->model()->data(index, eMyMoney::Model::Roles::IdRole).toString();
}

void NewSplitEditor::setCostCenterId(const QString& id)
{
    const auto baseIdx = MyMoneyFile::instance()->costCenterModel()->indexById(id);
    if (baseIdx.isValid()) {
        const auto index = MyMoneyFile::baseModel()->mapFromBaseSource(d->costCenterModel, baseIdx);
        if (index.isValid()) {
            d->ui->costCenterCombo->setCurrentIndex(index.row());
        }
    }
}

QString NewSplitEditor::number() const
{
    return d->ui->numberEdit->text();
}

void NewSplitEditor::setNumber(const QString& number)
{
    d->ui->numberEdit->setText(number);
}

QString NewSplitEditor::payeeId() const
{
    const auto idx = d->payeesModel->index(d->ui->payeeEdit->currentIndex(), 0);
    return idx.data(eMyMoney::Model::IdRole).toString();
}

void NewSplitEditor::setPayeeId(const QString& id)
{
    QModelIndexList indexes = d->payeesModel->match(d->payeesModel->index(0, 0),
                                                    eMyMoney::Model::IdRole,
                                                    QVariant(id),
                                                    1,
                                                    Qt::MatchFlags(Qt::MatchFlags(Qt::MatchExactly | Qt::MatchCaseSensitive | Qt::MatchRecursive)));
    int row(-1);
    if (!indexes.isEmpty()) {
        row = indexes.first().row();
    }
    d->ui->payeeEdit->setCurrentIndex(row);
}

void NewSplitEditor::setTagIdList(const QList<QString>& tagIds)
{
    d->ui->tagContainer->loadTags(tagIds);
}

QList<QString> NewSplitEditor::tagIdList() const
{
    return d->ui->tagContainer->selectedTags();
}

void NewSplitEditor::startLoadingSplit()
{
    d->loadingSplit = true;
}

void NewSplitEditor::finishLoadingSplit()
{
    d->loadingSplit = false;
}

void NewSplitEditor::setReadOnly(bool readOnly)
{
    if (d->readOnly != readOnly) {
        d->readOnly = readOnly;
        if (readOnly) {
            d->frameCollection->removeWidget(d->ui->enterButton);
            d->ui->enterButton->setDisabled(true);
        } else {
            // no need to enable the enter button here as the
            // framewidget will take care of it anyway
            d->frameCollection->addWidget(d->ui->enterButton);
        }
    }
}

QWidget* NewSplitEditor::setupUi(QWidget* parent)
{
    if (d->tabOrderUi == nullptr) {
        d->tabOrderUi = new Ui::NewSplitEditor;
    }
    d->tabOrderUi->setupUi(parent);
    return this;
}

void NewSplitEditor::storeTabOrder(const QStringList& tabOrder)
{
    d->m_tabOrder.setTabOrder(tabOrder);
}

bool NewSplitEditor::focusNextPrevChild(bool next)
{
    const auto widget = d->m_tabOrder.tabFocusHelper(next);

    if (widget != nullptr) {
        widget->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
        return true;
    }
    return QWidget::focusNextPrevChild(next);
}

bool NewSplitEditor::eventFilter(QObject* o, QEvent* e)
{
    auto cb = qobject_cast<QComboBox*>(o);

    if (cb) {
        // filter out wheel events for combo boxes if the popup view is not visible
        if ((e->type() == QEvent::Wheel) && !cb->view()->isVisible()) {
            return true;
        }

        if (e->type() == QEvent::FocusOut) {
            if (o == d->ui->accountCombo) {
                if (!d->ui->accountCombo->popup()->isVisible() && !cb->currentText().isEmpty()) {
                    const auto accountId = d->ui->accountCombo->getSelected();
                    const auto accountIdx = MyMoneyFile::instance()->accountsModel()->indexById(accountId);
                    if (!accountIdx.isValid() || accountIdx.data(eMyMoney::Model::AccountFullNameRole).toString().compare(cb->currentText())) {
                        d->createCategory();
                    }
                }

            } else if (o == d->ui->payeeEdit) {
                // in case the popup for the payee is visible we need to copy the
                // selected text into the combobox widget so that the payee can
                // be found in the list
                if (cb->lineEdit()->completer()->popup()->isVisible()) {
                    const auto view = cb->lineEdit()->completer()->popup();
                    const auto model = view->selectionModel();
                    const auto selectedRows = model->selectedRows();
                    if (!selectedRows.isEmpty()) {
                        cb->setCurrentText(selectedRows.at(0).data(eMyMoney::Model::PayeeNameRole).toString());
                    }
                }

                if (d->needCreatePayee(cb)) {
                    d->createPayee(cb);

                } else if (!cb->currentText().isEmpty()) {
                    const auto index(cb->findText(cb->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive));
                    if (index != -1) {
                        cb->setCurrentIndex(index);
                    } else {
                        d->createPayee();
                    }
                } else {
                    cb->setCurrentIndex(-1);
                }

            } else if (o == d->ui->tagContainer->tagCombo()) {
                if (!cb->currentText().isEmpty()) {
                    const auto index(cb->findText(cb->currentText(), Qt::MatchExactly | Qt::MatchCaseSensitive));
                    if (index != -1) {
                        cb->setCurrentIndex(index);
                    } else {
                        d->createTag();
                    }
                }
            }
        } else if (e->type() == QEvent::FocusIn) {
            if (o == d->ui->payeeEdit) {
                // set case sensitivity so that a payee with the same spelling
                // but different case will be presented in the popup view of
                // the completion box. We need to do that because the CaseSensitive
                // mode is set when the focus leaves the widget (see above).
                d->ui->payeeEdit->completer()->setCaseSensitivity(Qt::CaseInsensitive);
            }

        } else if (e->type() == QEvent::KeyPress) {
            // if it is a key press on a combobox
            const auto kev = static_cast<QKeyEvent*>(e);
            if (kev->modifiers() == Qt::NoModifier) {
                // no shift, ctrl, meta or alt
                if ((kev->key() == Qt::Key_Enter) || (kev->key() == Qt::Key_Return)) {
                    // and the return key and we use it to move between fields
                    if (d->baseEditor && d->baseEditor->enterMovesBetweenFields()) {
                        focusNextChild();
                        return true;
                    }
                }
            }
        }
    }

    if (e->type() == QEvent::KeyPress) {
        auto kev = static_cast<QKeyEvent*>(e);
        const auto keySeq = QKeySequence(kev->modifiers() | kev->key());

        if (pActions[eMenu::Action::EditTabOrder]->shortcuts().contains(keySeq)) {
            pActions[eMenu::Action::EditTabOrder]->setDisabled(true);
            d->ui->editTabOrderButton->setDisabled(true);
            TabOrderDialog::createAndExec(this);
            d->ui->editTabOrderButton->setEnabled(true);
            pActions[eMenu::Action::EditTabOrder]->setEnabled(true);
            return true;
        }

        if (o == d->ui->payeeEdit->completer()->popup()) {
            if (e->type() == QEvent::KeyPress) {
                if (kev->key() == Qt::Key_Enter || kev->key() == Qt::Key_Return) {
                    const auto view = d->ui->payeeEdit->completer()->popup();
                    // get the current index and toggle it once to
                    // an invalid one so that the signal is
                    // emitted to fill the full name into
                    // the payee edit widget
                    const auto idx = view->currentIndex();
                    view->setCurrentIndex(QModelIndex());
                    view->setCurrentIndex(idx);
                }
            }

        } else if (o == d->ui->memoEdit) {
            if ((kev->key() == Qt::Key_Enter) || (kev->key() == Qt::Key_Return)) {
                // and the return key and we use it to move between fields
                if (d->baseEditor && d->baseEditor->enterMovesBetweenFields()) {
                    if (kev->modifiers() == Qt::AltModifier) {
                        d->ui->memoEdit->insertPlainText(QLatin1String("\n"));
                        d->ui->memoEdit->textCursor().movePosition(QTextCursor::Right);
                    } else {
                        focusNextChild();
                    }
                    return true;
                }
            }
        }
    }

    return QWidget::eventFilter(o, e);
}

void NewSplitEditor::setProtectClosedAccount(bool protect)
{
    d->protectClosedAccount = protect;

    d->ui->creditDebitEdit->setDisabled(protect);
    d->ui->accountCombo->setDisabled(protect);

    if (protect) {
        const auto tip = i18nc("@info:tooltip Protected", "This widget is currently protected because the transaction references a closed account.");
        d->ui->accountCombo->setToolTip(tip);
        d->ui->creditDebitEdit->setToolTip(tip);
    } else {
        d->ui->accountCombo->setToolTip(QString());
        d->updateRateToolTip();
    }
}

void NewSplitEditor::setBaseTransactionEditor(TransactionEditorBase* editor)
{
    d->baseEditor = editor;
}
