/*
    SPDX-FileCopyrightText: 2026 George Schmidt
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <KLocalizedString>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneypayee.h"
#include "mymoneyprice.h"
#include "mymoneyschedule.h"
#include "mymoneysecurity.h"
#include "mymoneysplit.h"
#include "mymoneystatement.h"
#include "mymoneystatementreader.h"
#include "mymoneytransaction.h"
#include "mymoneytransactionfilter.h"
#include "transactionmatcher.h"

class StatementReaderTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void skipsOnlyPricesOfUnknownSecurities();
    void joinsSplitWithEarlierTransfer();
    void joinsSplitImportedFirst();
    void joinsSeveralTransfers();
    void joinsRepeatedAmounts();
    void joinsOnlyAsManyTransfersAsThereAreSplits();
    void prefersClosestDate();
    void keepsDateOfSplit();
    void keepsDetailsOfTransfer();
    void reimportAddsNothing();
    void canBeUnmatched();
    void keepsTransferOutsideMatchWindow();
    void joinsTransferWithOtherPayee();
    void keepsTransferToOtherAccount();
    void keepsTransferSeenFromBothSides();
    void keepsManualTransfer();
    void joinsSplitImportedFirstWithOtherDate_data();
    void joinsSplitImportedFirstWithOtherDate();
    void keepsDetailsOfTransferImportedLater();
    void joinsRepeatedAmountsImportedFirst();
    void prefersClosestSplit();
    void prefersCloserPlainTransfer();
    void reimportAfterSplitAddsNothing();
    void reimportSkipsOpenSplit();
    void canUnmatchTransferImportedLater();
    void joinsOnlyOneTransferPerSplit();
    void keepsSplitOutsideMatchWindow();
    void joinsSplitWithOtherPayee();
    void keepsSplitOfOtherAccount();
    void keepsSplitJoinedWithOtherAccount();
    void givesSameResultInEitherOrder_data();
    void givesSameResultInEitherOrder();
    void keepsDetailsEnteredByHand_data();
    void keepsDetailsEnteredByHand();
    void keepsReconcileDateOfTransfer();
    void unmatchRestoresState_data();
    void unmatchRestoresState();
    void keepsNumbersOfRepeatedAmounts();
    void reimportSkipsOpenSplitOnSameDate();
    void joinsManualSplitAsBefore();
    void joinsSplitOfOtherAccountOnSameDateAsBefore();
    void acceptsScheduleForSplit();
    void keepsTransferOfThirdAccount_data();
    void keepsTransferOfThirdAccount();
    void joinsFurtherTransferAfterAccept_data();
    void joinsFurtherTransferAfterAccept();
    void reimportAfterAcceptAddsNothing_data();
    void reimportAfterAcceptAddsNothing();
    void joinsTransfersWithOtherPayees_data();
    void joinsTransfersWithOtherPayees();
    void pairsAsManyAsPossible_data();
    void pairsAsManyAsPossible();
    void leavesTheOneFurthestAway();
    void pairsRepeatedSplitLines();
    void prefersSamePayee();
    void keepsWhatIsNoPair_data();
    void keepsWhatIsNoPair();
    void keepsManualTransferWithOtherPayee();
    void keepsDetailsOfTransferWithOtherPayee();
    void reimportWithOtherPayeesAddsNothing_data();
    void reimportWithOtherPayeesAddsNothing();
    void unmatchRestoresPayee();
    void keepsNumberOfTransferInEitherOrder_data();
    void keepsNumberOfTransferInEitherOrder();
    void unmatchRemovesNumberTakenOver();
    void acceptKeepsNumberTakenOver();
    void unmatchRemovesNumberOfJoinedTransfer();

private:
    MyMoneyStatement::Transaction
    entry(const QString& id, int day, int amount, const QList<QPair<QString, int>>& splits, const QString& payee = QStringLiteral("Somebody")) const;
    void import(const QString& accountId, const QList<MyMoneyStatement::Transaction>& transactions) const;
    void importSplit(int day = 8) const;
    int transactionCount() const;
    MyMoneyTransaction onlyTransaction() const;
    MyMoneyMoney balance(const QString& accountId) const;
    void acceptMatches() const;
    QString payeeOf(const MyMoneySplit& split) const;

    QString m_a;
    QString m_b;
    QString m_c;
    QString m_refund;
};

void StatementReaderTest::initTestCase()
{
    // keep the test away from the configuration of the user
    QStandardPaths::setTestModeEnabled(true);
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("kmymoney"));
}

void StatementReaderTest::init()
{
    auto file = MyMoneyFile::instance();
    file->unload();

    MyMoneyFileTransaction ft;
    file->addCurrency(MyMoneySecurity("USD", "US Dollar", "$"));
    file->setBaseCurrency(file->currency("USD"));

    const auto addAccount = [&](const QString& name, eMyMoney::Account::Type type, MyMoneyAccount parent) {
        MyMoneyAccount account;
        account.setName(name);
        account.setAccountType(type);
        account.setCurrencyId(QStringLiteral("USD"));
        account.setOpeningDate(QDate(2020, 1, 1));
        file->addAccount(account, parent);
        return account.id();
    };
    m_a = addAccount(QStringLiteral("A"), eMyMoney::Account::Type::Checkings, file->asset());
    m_b = addAccount(QStringLiteral("B"), eMyMoney::Account::Type::Checkings, file->asset());
    m_c = addAccount(QStringLiteral("C"), eMyMoney::Account::Type::CreditCard, file->liability());
    m_refund = addAccount(QStringLiteral("Refund"), eMyMoney::Account::Type::Income, file->income());
    ft.commit();
}

void StatementReaderTest::skipsOnlyPricesOfUnknownSecurities()
{
    auto file = MyMoneyFile::instance();
    MyMoneySecurity security;
    security.setName(QStringLiteral("Known Fund"));
    security.setTradingSymbol(QStringLiteral("KNW"));
    security.setTradingCurrency(QStringLiteral("USD"));
    security.setSecurityType(eMyMoney::Security::Type::Stock);
    MyMoneyFileTransaction ft;
    file->addSecurity(security);
    ft.commit();

    MyMoneyStatement statement;
    statement.m_accountId = m_a;
    const QList<QPair<QString, int>> prices{{QStringLiteral("Unknown Fund"), 5}, {QStringLiteral("KNW"), 7}};
    for (const auto& entry : prices) {
        MyMoneyStatement::Price price;
        price.m_strSecurity = entry.first;
        price.m_date = QDate(2025, 1, 10);
        price.m_amount = MyMoneyMoney(entry.second, 1);
        statement.m_listPrices += price;
    }

    MyMoneyStatementReader reader;
    QVERIFY(reader.import(statement));

    const auto price = file->price(security.id(), QStringLiteral("USD"), QDate(2025, 1, 10), true);
    QVERIFY(price.isValid());
    QCOMPARE(price.rate(QStringLiteral("USD")), MyMoneyMoney(7, 1));
}

MyMoneyStatement::Transaction
StatementReaderTest::entry(const QString& id, int day, int amount, const QList<QPair<QString, int>>& splits, const QString& payee) const
{
    MyMoneyStatement::Transaction transaction;
    transaction.m_strBankID = id;
    transaction.m_datePosted = QDate(2025, 1, day);
    transaction.m_amount = MyMoneyMoney(amount, 1);
    transaction.m_strPayee = payee;
    for (const auto& split : splits) {
        MyMoneyStatement::Split s;
        s.m_accountId = split.first;
        s.m_amount = MyMoneyMoney(split.second, 1);
        transaction.m_listSplits.append(s);
    }
    return transaction;
}

void StatementReaderTest::import(const QString& accountId, const QList<MyMoneyStatement::Transaction>& transactions) const
{
    MyMoneyStatement statement;
    statement.m_accountId = accountId;
    statement.m_strAccountName = MyMoneyFile::instance()->account(accountId).name();
    statement.m_eType = eMyMoney::Statement::Type::Checkings;
    statement.m_skipCategoryMatching = true;
    statement.m_listTransactions = transactions;

    MyMoneyStatementReader reader;
    reader.setPayeeCreationMode(eMyMoney::Account::PayeeCreation::AutomaticCreaation);
    reader.setAskPayeeCategory(false);
    reader.import(statement);
}

// B receives 1900, of which 1850 is a transfer from A
void StatementReaderTest::importSplit(int day) const
{
    import(m_b, {entry("b1", day, 1900, {{m_a, -1850}, {m_refund, -50}})});
}

int StatementReaderTest::transactionCount() const
{
    return MyMoneyFile::instance()->transactionCount();
}

MyMoneyTransaction StatementReaderTest::onlyTransaction() const
{
    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);
    return transactions.value(0);
}

MyMoneyMoney StatementReaderTest::balance(const QString& accountId) const
{
    return MyMoneyFile::instance()->balance(accountId);
}

void StatementReaderTest::acceptMatches() const
{
    const auto file = MyMoneyFile::instance();
    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    file->transactionList(transactions, filter);

    // the list has a transaction once for each of its splits
    MyMoneyFileTransaction ft;
    for (const auto& listed : std::as_const(transactions)) {
        const auto transaction = file->transaction(listed.id());
        const auto splits = transaction.splits();
        for (const auto& split : splits) {
            if (split.isMatched())
                TransactionMatcher().accept(file->transaction(listed.id()), split);
        }
    }
    ft.commit();
}

QString StatementReaderTest::payeeOf(const MyMoneySplit& split) const
{
    return MyMoneyFile::instance()->payee(split.payeeId()).name();
}

void StatementReaderTest::joinsSplitWithEarlierTransfer()
{
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});
    importSplit();

    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1900, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::joinsSplitImportedFirst()
{
    importSplit();
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});

    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1900, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::joinsSeveralTransfers()
{
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});
    import(m_c, {entry("c1", 7, -100, {{m_b, 100}})});
    import(m_b, {entry("b1", 8, 2000, {{m_a, -1850}, {m_c, -100}, {m_refund, -50}})});

    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(2000, 1));
    QCOMPARE(balance(m_c), MyMoneyMoney(-100, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::joinsRepeatedAmounts()
{
    import(m_a, {entry("a1", 8, -700, {{m_b, 700}}), entry("a2", 8, -700, {{m_b, 700}})});
    QCOMPARE(transactionCount(), 2);
    import(m_b, {entry("b1", 8, 1450, {{m_a, -700}, {m_a, -700}, {m_refund, -50}})});

    QCOMPARE(balance(m_a), MyMoneyMoney(-1400, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1450, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::joinsOnlyAsManyTransfersAsThereAreSplits()
{
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}}), entry("a2", 8, -1850, {{m_b, 1850}})});
    importSplit();

    QCOMPARE(balance(m_a), MyMoneyMoney(-3700, 1));
    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::prefersClosestDate()
{
    import(m_a, {entry("a1", 5, -1850, {{m_b, 1850}}), entry("a2", 9, -1850, {{m_b, 1850}})});
    QCOMPARE(transactionCount(), 2);
    importSplit();

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions)) {
        if (transaction.splitCount() == 2)
            QCOMPARE(transaction.postDate(), QDate(2025, 1, 5));
    }
}

void StatementReaderTest::keepsDateOfSplit()
{
    import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
    importSplit();

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(transactions.constFirst().postDate(), QDate(2025, 1, 8));
}

void StatementReaderTest::keepsDetailsOfTransfer()
{
    auto transfer = entry("a1", 8, -1850, {{m_b, 1850}});
    transfer.m_strNumber = QStringLiteral("102");
    transfer.m_strMemo = QStringLiteral("check to B");
    transfer.m_reconcile = eMyMoney::Split::State::Reconciled;
    import(m_a, {transfer});
    importSplit();

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);
    QCOMPARE(transactionCount(), 1);

    const auto split = transactions.constFirst().splitByAccount(m_a);
    QCOMPARE(split.number(), QStringLiteral("102"));
    QCOMPARE(split.reconcileFlag(), eMyMoney::Split::State::Reconciled);
    QVERIFY(split.memo().contains(QStringLiteral("check to B")));
    QVERIFY(!split.bankID().isEmpty());
}

void StatementReaderTest::reimportAddsNothing()
{
    for (int pass = 0; pass < 2; ++pass) {
        import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
        importSplit();
    }

    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1900, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::canBeUnmatched()
{
    import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
    importSplit();
    QCOMPARE(transactionCount(), 1);

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);
    const auto split = transactions.constFirst().splitByAccount(m_a);
    QVERIFY(split.isMatched());

    MyMoneyFileTransaction ft;
    TransactionMatcher().unmatch(transactions.constFirst(), split);
    ft.commit();

    QCOMPARE(transactionCount(), 2);
    QCOMPARE(balance(m_a), MyMoneyMoney(-3700, 1));
}

void StatementReaderTest::keepsTransferOutsideMatchWindow()
{
    import(m_a, {entry("a1", 1, -1850, {{m_b, 1850}})});
    importSplit(25);

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::joinsTransferWithOtherPayee()
{
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}}, QStringLiteral("Somebody else"))});
    importSplit();

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(payeeOf(onlyTransaction().splitByAccount(m_a)), QStringLiteral("Somebody else"));
    QCOMPARE(payeeOf(onlyTransaction().splitByAccount(m_b)), QStringLiteral("Somebody"));
}

void StatementReaderTest::keepsTransferToOtherAccount()
{
    import(m_a, {entry("a1", 8, -1850, {{m_c, 1850}})});
    importSplit();

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::keepsTransferSeenFromBothSides()
{
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});
    import(m_b, {entry("b0", 8, 1850, {{m_a, -1850}})});
    QCOMPARE(transactionCount(), 1);
    importSplit();

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::keepsManualTransfer()
{
    MyMoneyTransaction transaction;
    transaction.setPostDate(QDate(2025, 1, 8));
    transaction.setCommodity(QStringLiteral("USD"));
    const auto addSplit = [&](const QString& accountId, int amount) {
        MyMoneySplit split;
        split.setAccountId(accountId);
        split.setShares(MyMoneyMoney(amount, 1));
        split.setValue(MyMoneyMoney(amount, 1));
        transaction.addSplit(split);
    };
    addSplit(m_a, -1850);
    addSplit(m_b, 1850);

    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addTransaction(transaction);
    ft.commit();
    importSplit();

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::joinsSplitImportedFirstWithOtherDate_data()
{
    QTest::addColumn<int>("day");
    QTest::newRow("window start") << 4;
    QTest::newRow("earlier") << 6;
    QTest::newRow("later") << 10;
    QTest::newRow("window end") << 12;
}

void StatementReaderTest::joinsSplitImportedFirstWithOtherDate()
{
    QFETCH(int, day);
    importSplit();
    import(m_a, {entry("a1", day, -1850, {{m_b, 1850}})});

    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1900, 1));
    QCOMPARE(transactionCount(), 1);

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);
    QCOMPARE(transactions.constFirst().postDate(), QDate(2025, 1, 8));
}

void StatementReaderTest::keepsDetailsOfTransferImportedLater()
{
    importSplit();
    auto transfer = entry("a1", 6, -1850, {{m_b, 1850}});
    transfer.m_strNumber = QStringLiteral("102");
    transfer.m_strMemo = QStringLiteral("check to B");
    transfer.m_reconcile = eMyMoney::Split::State::Reconciled;
    import(m_a, {transfer});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);
    QCOMPARE(transactionCount(), 1);

    const auto split = transactions.constFirst().splitByAccount(m_a);
    QCOMPARE(split.number(), QStringLiteral("102"));
    QCOMPARE(split.reconcileFlag(), eMyMoney::Split::State::Reconciled);
    QVERIFY(split.memo().contains(QStringLiteral("check to B")));
    QVERIFY(!split.bankID().isEmpty());
}

void StatementReaderTest::joinsRepeatedAmountsImportedFirst()
{
    import(m_b, {entry("b1", 8, 1450, {{m_a, -700}, {m_a, -700}, {m_refund, -50}})});
    import(m_a, {entry("a1", 6, -700, {{m_b, 700}}), entry("a2", 7, -700, {{m_b, 700}})});

    QCOMPARE(balance(m_a), MyMoneyMoney(-1400, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1450, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::prefersClosestSplit()
{
    importSplit(5);
    import(m_b, {entry("b2", 10, 1950, {{m_a, -1850}, {m_refund, -100}})});
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions))
        QCOMPARE(transaction.splitByAccount(m_a).isMatched(), transaction.postDate() == QDate(2025, 1, 10));
}

void StatementReaderTest::prefersCloserPlainTransfer()
{
    importSplit(5);
    import(m_b, {entry("b2", 10, 1850, {{m_a, -1850}})});
    import(m_a, {entry("a1", 9, -1850, {{m_b, 1850}})});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions))
        QCOMPARE(transaction.splitByAccount(m_a).isMatched(), transaction.splitCount() == 2);
}

void StatementReaderTest::reimportAfterSplitAddsNothing()
{
    for (int pass = 0; pass < 2; ++pass) {
        importSplit();
        import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
    }

    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1900, 1));
    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::reimportSkipsOpenSplit()
{
    // the open split is found before the one which has been joined with the transfer
    importSplit(5);
    import(m_b, {entry("b2", 9, 1950, {{m_a, -1850}, {m_refund, -100}})});
    for (int pass = 0; pass < 2; ++pass)
        import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions))
        QCOMPARE(transaction.splitByAccount(m_a).isMatched(), transaction.postDate() == QDate(2025, 1, 9));
}

void StatementReaderTest::canUnmatchTransferImportedLater()
{
    importSplit();
    import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
    QCOMPARE(transactionCount(), 1);

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    MyMoneyFileTransaction ft;
    TransactionMatcher().unmatch(transactions.constFirst(), transactions.constFirst().splitByAccount(m_a));
    ft.commit();

    QCOMPARE(transactionCount(), 2);
    QCOMPARE(balance(m_a), MyMoneyMoney(-3700, 1));
    transactions.clear();
    MyMoneyFile::instance()->transactionList(transactions, filter);
    for (const auto& transaction : std::as_const(transactions))
        QCOMPARE(transaction.postDate(), QDate(2025, 1, transaction.splitCount() == 2 ? 6 : 8));
}

void StatementReaderTest::joinsOnlyOneTransferPerSplit()
{
    importSplit();
    import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}}), entry("a2", 7, -1850, {{m_b, 1850}})});

    QCOMPARE(balance(m_a), MyMoneyMoney(-3700, 1));
    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::keepsSplitOutsideMatchWindow()
{
    importSplit();
    import(m_a, {entry("a1", 13, -1850, {{m_b, 1850}})});

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::joinsSplitWithOtherPayee()
{
    importSplit();
    import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}}, QStringLiteral("Somebody else"))});

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(onlyTransaction().postDate(), QDate(2025, 1, 8));
    QCOMPARE(payeeOf(onlyTransaction().splitByAccount(m_a)), QStringLiteral("Somebody else"));
}

void StatementReaderTest::keepsSplitOfOtherAccount()
{
    importSplit();
    import(m_a, {entry("a1", 6, -1850, {{m_c, 1850}})});

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::keepsSplitJoinedWithOtherAccount()
{
    // C has been joined with the split of B, but the transfer from A is to B and not to C
    import(m_b, {entry("b1", 8, 250, {{m_a, -100}, {m_c, -100}, {m_refund, -50}})});
    import(m_c, {entry("c1", 8, -100, {{m_b, 100}})});
    QCOMPARE(transactionCount(), 1);
    import(m_a, {entry("a1", 6, -100, {{m_c, 100}})});

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::givesSameResultInEitherOrder_data()
{
    QTest::addColumn<int>("day");
    QTest::addColumn<eMyMoney::Split::State>("state");
    QTest::newRow("same date, no state") << 8 << eMyMoney::Split::State::NotReconciled;
    QTest::newRow("same date, cleared") << 8 << eMyMoney::Split::State::Cleared;
    QTest::newRow("same date, reconciled") << 8 << eMyMoney::Split::State::Reconciled;
    QTest::newRow("other date, reconciled") << 6 << eMyMoney::Split::State::Reconciled;
}

void StatementReaderTest::givesSameResultInEitherOrder()
{
    QFETCH(int, day);
    QFETCH(eMyMoney::Split::State, state);

    auto transfer = entry("a1", day, -1850, {{m_b, 1850}});
    transfer.m_strNumber = QStringLiteral("102");
    transfer.m_strMemo = QStringLiteral("check to B");
    transfer.m_reconcile = state;

    QStringList results;
    for (const bool splitFirst : {false, true}) {
        init();
        if (splitFirst)
            importSplit();
        import(m_a, {transfer});
        if (!splitFirst)
            importSplit();

        QCOMPARE(transactionCount(), 1);
        const auto transaction = onlyTransaction();
        const auto split = transaction.splitByAccount(m_a);
        QCOMPARE(split.number(), QStringLiteral("102"));
        // matching clears a split without a state
        QCOMPARE(split.reconcileFlag(), state == eMyMoney::Split::State::NotReconciled ? eMyMoney::Split::State::Cleared : state);
        results << QStringList({split.number(),
                                QString::number(static_cast<int>(split.reconcileFlag())),
                                split.memo(),
                                split.bankID(),
                                transaction.postDate().toString(Qt::ISODate),
                                balance(m_a).toString(),
                                balance(m_b).toString()})
                       .join(QLatin1Char('|'));
    }
    QCOMPARE(results.at(1), results.at(0));
}

void StatementReaderTest::keepsDetailsEnteredByHand_data()
{
    QTest::addColumn<int>("day");
    QTest::addColumn<QString>("number");
    QTest::newRow("same date") << 8 << QString();
    QTest::newRow("same date, other number") << 8 << QStringLiteral("102");
    QTest::newRow("other date") << 6 << QString();
    QTest::newRow("other date, other number") << 6 << QStringLiteral("102");
}

void StatementReaderTest::keepsDetailsEnteredByHand()
{
    QFETCH(int, day);
    QFETCH(QString, number);

    importSplit();
    auto edited = onlyTransaction();
    auto editedSplit = edited.splitByAccount(m_a);
    editedSplit.setNumber(QStringLiteral("555"));
    editedSplit.setReconcileFlag(eMyMoney::Split::State::Reconciled);
    editedSplit.setReconcileDate(QDate(2025, 1, 31));
    edited.modifySplit(editedSplit);
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->modifyTransaction(edited);
    ft.commit();

    auto transfer = entry("a1", day, -1850, {{m_b, 1850}});
    transfer.m_strNumber = number;
    import(m_a, {transfer});

    QCOMPARE(transactionCount(), 1);
    const auto split = onlyTransaction().splitByAccount(m_a);
    QCOMPARE(split.number(), QStringLiteral("555"));
    QCOMPARE(split.reconcileFlag(), eMyMoney::Split::State::Reconciled);
    QCOMPARE(split.reconcileDate(), QDate(2025, 1, 31));
}

void StatementReaderTest::keepsReconcileDateOfTransfer()
{
    import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
    auto edited = onlyTransaction();
    auto editedSplit = edited.splitByAccount(m_a);
    editedSplit.setReconcileFlag(eMyMoney::Split::State::Reconciled);
    editedSplit.setReconcileDate(QDate(2025, 1, 31));
    edited.modifySplit(editedSplit);
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->modifyTransaction(edited);
    ft.commit();

    importSplit();

    QCOMPARE(transactionCount(), 1);
    const auto split = onlyTransaction().splitByAccount(m_a);
    QCOMPARE(split.reconcileFlag(), eMyMoney::Split::State::Reconciled);
    QCOMPARE(split.reconcileDate(), QDate(2025, 1, 31));
}

void StatementReaderTest::unmatchRestoresState_data()
{
    QTest::addColumn<int>("day");
    QTest::addColumn<bool>("splitFirst");
    QTest::newRow("same date, split first") << 8 << true;
    QTest::newRow("other date, split first") << 6 << true;
    QTest::newRow("same date, transfer first") << 8 << false;
}

void StatementReaderTest::unmatchRestoresState()
{
    QFETCH(int, day);
    QFETCH(bool, splitFirst);

    auto transfer = entry("a1", day, -1850, {{m_b, 1850}});
    transfer.m_reconcile = eMyMoney::Split::State::Reconciled;
    if (splitFirst)
        importSplit();
    import(m_a, {transfer});
    if (!splitFirst)
        importSplit();

    QCOMPARE(transactionCount(), 1);
    const auto matched = onlyTransaction();
    MyMoneyFileTransaction ft;
    TransactionMatcher().unmatch(matched, matched.splitByAccount(m_a));
    ft.commit();

    QCOMPARE(transactionCount(), 2);
    const auto split = MyMoneyFile::instance()->transaction(matched.id()).splitByAccount(m_a);
    QCOMPARE(split.reconcileFlag(), eMyMoney::Split::State::NotReconciled);
}

void StatementReaderTest::keepsNumbersOfRepeatedAmounts()
{
    import(m_b, {entry("b1", 8, 1450, {{m_a, -700}, {m_a, -700}, {m_refund, -50}})});
    auto first = entry("a1", 8, -700, {{m_b, 700}});
    auto second = entry("a2", 8, -700, {{m_b, 700}});
    first.m_strNumber = QStringLiteral("101");
    second.m_strNumber = QStringLiteral("102");
    import(m_a, {first, second});

    QCOMPARE(transactionCount(), 1);
    QStringList numbers;
    const auto splits = onlyTransaction().splits();
    for (const auto& split : splits) {
        if (split.accountId() == m_a)
            numbers << split.number();
    }
    numbers.sort();
    QCOMPARE(numbers, QStringList({QStringLiteral("101"), QStringLiteral("102")}));
}

void StatementReaderTest::reimportSkipsOpenSplitOnSameDate()
{
    import(m_b, {entry("b2", 9, 1950, {{m_a, -1850}, {m_refund, -100}})});
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});
    importSplit();
    // the open split has the date of the transfer, but that has already been joined with the other one
    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions))
        QCOMPARE(transaction.splitByAccount(m_a).isMatched(), transaction.postDate() == QDate(2025, 1, 9));
}

void StatementReaderTest::joinsManualSplitAsBefore()
{
    MyMoneyTransaction transaction;
    transaction.setPostDate(QDate(2025, 1, 8));
    transaction.setCommodity(QStringLiteral("USD"));
    const auto addSplit = [&](const QString& accountId, int amount) {
        MyMoneySplit split;
        split.setAccountId(accountId);
        split.setShares(MyMoneyMoney(amount, 1));
        split.setValue(MyMoneyMoney(amount, 1));
        transaction.addSplit(split);
    };
    addSplit(m_b, 1900);
    addSplit(m_a, -1850);
    addSplit(m_refund, -50);
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addTransaction(transaction);
    ft.commit();

    import(m_a, {entry("a1", 8, -1850, {{m_b, 1850}})});

    QCOMPARE(transactionCount(), 1);
    QVERIFY(onlyTransaction().splitByAccount(m_a).isMatched());
}

void StatementReaderTest::joinsSplitOfOtherAccountOnSameDateAsBefore()
{
    // a match on the same date does not depend on the other account
    importSplit();
    import(m_a, {entry("a1", 8, -1850, {{m_c, 1850}})});

    QCOMPARE(transactionCount(), 1);
}

void StatementReaderTest::acceptsScheduleForSplit()
{
    MyMoneyTransaction planned;
    planned.setPostDate(QDate(2025, 1, 8));
    planned.setCommodity(QStringLiteral("USD"));
    const auto addSplit = [&](const QString& accountId, int amount) {
        MyMoneySplit split;
        split.setAccountId(accountId);
        split.setShares(MyMoneyMoney(amount, 1));
        split.setValue(MyMoneyMoney(amount, 1));
        planned.addSplit(split);
    };
    addSplit(m_b, 1900);
    addSplit(m_a, -1850);
    addSplit(m_refund, -50);

    MyMoneySchedule schedule(QStringLiteral("Planned"),
                             eMyMoney::Schedule::Type::Deposit,
                             eMyMoney::Schedule::Occurrence::Monthly,
                             1,
                             eMyMoney::Schedule::PaymentType::BankTransfer,
                             QDate(2025, 1, 8),
                             QDate(),
                             false,
                             false);
    schedule.setTransaction(planned);
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addSchedule(schedule);
    ft.commit();

    // accept the schedule, any further dialog is an error
    int dialogs = 0;
    QTimer answer;
    connect(&answer, &QTimer::timeout, this, [&]() {
        const auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        const auto buttons = dialog->findChild<QDialogButtonBox*>();
        if (++dialogs == 1 && buttons && buttons->button(QDialogButtonBox::Yes))
            buttons->button(QDialogButtonBox::Yes)->click();
        else
            dialog->reject();
    });
    answer.start(50);
    importSplit();
    answer.stop();

    QCOMPARE(dialogs, 1);
    QCOMPARE(transactionCount(), 1);
    QVERIFY(onlyTransaction().splitByAccount(m_b).isMatched());
}

void StatementReaderTest::keepsTransferOfThirdAccount_data()
{
    QTest::addColumn<QString>("route");
    QTest::addColumn<bool>("accept");
    QTest::newRow("split first") << QStringLiteral("split first") << false;
    QTest::newRow("split first, accepted") << QStringLiteral("split first") << true;
    QTest::newRow("transfer first") << QStringLiteral("transfer first") << false;
    QTest::newRow("transfer first, accepted") << QStringLiteral("transfer first") << true;
    QTest::newRow("no details") << QStringLiteral("no details") << false;
    QTest::newRow("no details, accepted") << QStringLiteral("no details") << true;
    QTest::newRow("by hand") << QStringLiteral("by hand") << false;
    QTest::newRow("by hand, accepted") << QStringLiteral("by hand") << true;
}

void StatementReaderTest::keepsTransferOfThirdAccount()
{
    QFETCH(QString, route);
    QFETCH(bool, accept);

    const auto split = entry("b1", 8, 250, {{m_a, -100}, {m_c, -100}, {m_refund, -50}});
    if (route == QLatin1String("transfer first")) {
        import(m_c, {entry("c1", 8, -100, {{m_b, 100}})});
        import(m_b, {split});
    } else if (route == QLatin1String("no details")) {
        // like OFX, which doesn't name the other account
        import(m_b, {split});
        import(m_c, {entry("c1", 8, -100, {})});
    } else if (route == QLatin1String("by hand")) {
        import(m_b, {split});
        const auto target = onlyTransaction();
        import(m_c, {entry("c1", 20, -100, {{m_b, 100}})});
        QCOMPARE(transactionCount(), 2);

        MyMoneyTransactionFilter filter;
        QList<MyMoneyTransaction> transactions;
        MyMoneyFile::instance()->transactionList(transactions, filter);
        MyMoneyTransaction transfer;
        for (const auto& transaction : std::as_const(transactions)) {
            if (transaction.id() != target.id())
                transfer = transaction;
        }
        MyMoneyFileTransaction ft;
        TransactionMatcher().match(target, target.splitByAccount(m_c), transfer, transfer.splitByAccount(m_c), true);
        ft.commit();
    } else {
        import(m_b, {split});
        import(m_c, {entry("c1", 8, -100, {{m_b, 100}})});
    }
    QCOMPARE(transactionCount(), 1);
    if (accept)
        acceptMatches();

    // B's transaction has the same amount in A, but this transfer is to C
    // matching by hand has moved the split transaction to the date of the transfer
    import(m_a, {entry("a1", route == QLatin1String("by hand") ? 18 : 6, -100, {{m_c, 100}})});

    QCOMPARE(transactionCount(), 2);
    QCOMPARE(balance(m_a), MyMoneyMoney(-200, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(250, 1));
    QCOMPARE(balance(m_c), MyMoneyMoney(0, 1));
}

void StatementReaderTest::joinsFurtherTransferAfterAccept_data()
{
    QTest::addColumn<bool>("splitFirst");
    QTest::addColumn<int>("day");
    QTest::newRow("split first, same date") << true << 8;
    QTest::newRow("split first, other date") << true << 6;
    QTest::newRow("transfer first, same date") << false << 8;
    QTest::newRow("transfer first, other date") << false << 6;
}

void StatementReaderTest::joinsFurtherTransferAfterAccept()
{
    QFETCH(bool, splitFirst);
    QFETCH(int, day);

    const auto split = entry("b1", 8, 250, {{m_a, -100}, {m_c, -100}, {m_refund, -50}});
    if (splitFirst)
        import(m_b, {split});
    import(m_c, {entry("c1", 8, -100, {{m_b, 100}})});
    if (!splitFirst)
        import(m_b, {split});
    acceptMatches();

    auto transfer = entry("a1", day, -100, {{m_b, 100}});
    transfer.m_strNumber = QStringLiteral("102");
    import(m_a, {transfer});

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(onlyTransaction().postDate(), QDate(2025, 1, 8));
    QCOMPARE(onlyTransaction().splitByAccount(m_a).number(), QStringLiteral("102"));
}

void StatementReaderTest::reimportAfterAcceptAddsNothing_data()
{
    QTest::addColumn<bool>("splitFirst");
    QTest::newRow("split first") << true;
    QTest::newRow("transfer first") << false;
}

void StatementReaderTest::reimportAfterAcceptAddsNothing()
{
    QFETCH(bool, splitFirst);

    for (int pass = 0; pass < 2; ++pass) {
        if (splitFirst)
            importSplit();
        import(m_a, {entry("a1", 6, -1850, {{m_b, 1850}})});
        if (!splitFirst)
            importSplit();
        acceptMatches();
    }

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(balance(m_a), MyMoneyMoney(-1850, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1900, 1));
}

void StatementReaderTest::joinsTransfersWithOtherPayees_data()
{
    QTest::addColumn<int>("day");
    QTest::addColumn<bool>("aFirst");
    QTest::newRow("same date") << 8 << true;
    QTest::newRow("same date, other order") << 8 << false;
    QTest::newRow("window start") << 4 << true;
    QTest::newRow("window start, other order") << 4 << false;
    QTest::newRow("window end") << 12 << true;
    QTest::newRow("window end, other order") << 12 << false;
}

void StatementReaderTest::joinsTransfersWithOtherPayees()
{
    QFETCH(int, day);
    QFETCH(bool, aFirst);

    const auto out = entry("a1", day, -25, {{m_b, 25}}, QStringLiteral("Shop"));
    const auto in = entry("b1", 8, 25, {{m_a, -25}}, QStringLiteral("Person"));
    if (aFirst)
        import(m_a, {out});
    import(m_b, {in});
    if (!aFirst)
        import(m_a, {out});

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(balance(m_a), MyMoneyMoney(-25, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(25, 1));
    const auto transaction = onlyTransaction();
    QCOMPARE(payeeOf(transaction.splitByAccount(m_a)), QStringLiteral("Shop"));
    QCOMPARE(payeeOf(transaction.splitByAccount(m_b)), QStringLiteral("Person"));
    // like other plain transfers, it has the date of the side imported later
    QCOMPARE(transaction.postDate(), QDate(2025, 1, aFirst ? 8 : day));
}

void StatementReaderTest::pairsAsManyAsPossible_data()
{
    QTest::addColumn<QList<int>>("deposits");
    QTest::addColumn<QList<int>>("charges");
    QTest::addColumn<int>("transfers");
    QTest::newRow("two and two") << QList<int>{9, 9} << QList<int>{6, 7} << 2;
    QTest::newRow("two and one") << QList<int>{9, 9} << QList<int>{7} << 2;
    QTest::newRow("one and two") << QList<int>{9} << QList<int>{6, 7} << 2;
    QTest::newRow("three and two") << QList<int>{7, 8, 9} << QList<int>{7, 9} << 3;
    // pairing the closest dates first would leave two of them alone
    QTest::newRow("chain") << QList<int>{1, 5} << QList<int>{4, 8} << 2;
    QTest::newRow("statement not sorted") << QList<int>{5, 1} << QList<int>{8, 4} << 2;
    QTest::newRow("one out of reach") << QList<int>{2, 9} << QList<int>{9, 20} << 3;
}

void StatementReaderTest::pairsAsManyAsPossible()
{
    QFETCH(QList<int>, deposits);
    QFETCH(QList<int>, charges);
    QFETCH(int, transfers);

    QList<MyMoneyStatement::Transaction> in;
    QList<MyMoneyStatement::Transaction> out;
    for (const auto day : std::as_const(deposits))
        in << entry(QStringLiteral("a%1").arg(in.count()), day, 25, {{m_b, -25}}, QStringLiteral("Person %1").arg(in.count()));
    for (const auto day : std::as_const(charges))
        out << entry(QStringLiteral("b%1").arg(out.count()), day, -25, {{m_a, 25}}, QStringLiteral("Shop %1").arg(out.count()));
    import(m_a, in);
    import(m_b, out);

    QCOMPARE(transactionCount(), transfers);
    QCOMPARE(balance(m_a), MyMoneyMoney(25 * transfers, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(-25 * transfers, 1));
}

void StatementReaderTest::leavesTheOneFurthestAway()
{
    import(m_a, {entry("a1", 5, 25, {{m_b, -25}}, QStringLiteral("Far")), entry("a2", 9, 25, {{m_b, -25}}, QStringLiteral("Near"))});
    import(m_b, {entry("b1", 8, -25, {{m_a, 25}}, QStringLiteral("Shop"))});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions)) {
        const bool joined = !transaction.splitByAccount(m_b).bankID().isEmpty();
        QCOMPARE(payeeOf(transaction.splitByAccount(m_a)), joined ? QStringLiteral("Near") : QStringLiteral("Far"));
    }
}

void StatementReaderTest::pairsRepeatedSplitLines()
{
    import(m_a, {entry("a1", 8, -700, {{m_b, 700}}, QStringLiteral("One")), entry("a2", 8, -700, {{m_b, 700}}, QStringLiteral("Two"))});
    import(m_b, {entry("b1", 8, 1450, {{m_a, -700}, {m_a, -700}, {m_refund, -50}})});

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(balance(m_a), MyMoneyMoney(-1400, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(1450, 1));
}

void StatementReaderTest::prefersSamePayee()
{
    import(m_a, {entry("a1", 8, -25, {{m_b, 25}})});
    import(m_b, {entry("b1", 8, 25, {{m_a, -25}}, QStringLiteral("Other")), entry("b2", 9, 25, {{m_a, -25}})});

    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);

    QCOMPARE(transactionCount(), 2);
    for (const auto& transaction : std::as_const(transactions)) {
        const bool joined = !transaction.splitByAccount(m_a).bankID().isEmpty();
        QCOMPARE(payeeOf(transaction.splitByAccount(m_b)), joined ? QStringLiteral("Somebody") : QStringLiteral("Other"));
    }
}

void StatementReaderTest::keepsWhatIsNoPair_data()
{
    QTest::addColumn<int>("day");
    QTest::addColumn<int>("amount");
    QTest::addColumn<QString>("other");
    QTest::newRow("other amount") << 8 << 24 << QStringLiteral("A");
    QTest::newRow("same direction") << 8 << -25 << QStringLiteral("A");
    QTest::newRow("before window") << 3 << 25 << QStringLiteral("A");
    QTest::newRow("after window") << 13 << 25 << QStringLiteral("A");
    QTest::newRow("other account") << 8 << 25 << QStringLiteral("C");
    QTest::newRow("category") << 8 << 25 << QStringLiteral("Refund");
    QTest::newRow("account not stated") << 8 << 25 << QString();
}

void StatementReaderTest::keepsWhatIsNoPair()
{
    QFETCH(int, day);
    QFETCH(int, amount);
    QFETCH(QString, other);

    import(m_a, {entry("a1", 8, -25, {{m_b, 25}}, QStringLiteral("Shop"))});
    QList<QPair<QString, int>> splits;
    if (other == QLatin1String("A"))
        splits.append({m_a, -amount});
    else if (other == QLatin1String("C"))
        splits.append({m_c, -amount});
    else if (!other.isEmpty())
        splits.append({m_refund, -amount});
    import(m_b, {entry("b1", day, amount, splits, QStringLiteral("Person"))});

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::keepsManualTransferWithOtherPayee()
{
    import(m_a, {entry("a1", 8, -25, {{m_b, 25}}, QStringLiteral("Shop"))});
    auto manual = onlyTransaction();
    manual.setImported(false);
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->modifyTransaction(manual);
    ft.commit();
    import(m_b, {entry("b1", 8, 25, {{m_a, -25}}, QStringLiteral("Person"))});

    QCOMPARE(transactionCount(), 2);
}

void StatementReaderTest::keepsDetailsOfTransferWithOtherPayee()
{
    import(m_a, {entry("a1", 8, -25, {{m_b, 25}}, QStringLiteral("Shop"))});
    auto in = entry("b1", 9, 25, {{m_a, -25}}, QStringLiteral("Person"));
    in.m_strNumber = QStringLiteral("102");
    in.m_strMemo = QStringLiteral("from A");
    in.m_reconcile = eMyMoney::Split::State::Reconciled;
    import(m_b, {in});

    QCOMPARE(transactionCount(), 1);
    const auto split = onlyTransaction().splitByAccount(m_b);
    QCOMPARE(split.number(), QStringLiteral("102"));
    QCOMPARE(split.reconcileFlag(), eMyMoney::Split::State::Reconciled);
    QVERIFY(split.memo().contains(QStringLiteral("from A")));
}

void StatementReaderTest::reimportWithOtherPayeesAddsNothing_data()
{
    QTest::addColumn<bool>("accept");
    QTest::newRow("matched") << false;
    QTest::newRow("accepted") << true;
}

void StatementReaderTest::reimportWithOtherPayeesAddsNothing()
{
    QFETCH(bool, accept);

    for (int pass = 0; pass < 2; ++pass) {
        import(m_a, {entry("a1", 9, 25, {{m_b, -25}}, QStringLiteral("Person 1")), entry("a2", 9, 25, {{m_b, -25}}, QStringLiteral("Person 2"))});
        import(m_b, {entry("b1", 6, -25, {{m_a, 25}}, QStringLiteral("Shop 1")), entry("b2", 7, -25, {{m_a, 25}}, QStringLiteral("Shop 2"))});
        if (accept)
            acceptMatches();
    }

    QCOMPARE(transactionCount(), 2);
    QCOMPARE(balance(m_a), MyMoneyMoney(50, 1));
    QCOMPARE(balance(m_b), MyMoneyMoney(-50, 1));
}

void StatementReaderTest::unmatchRestoresPayee()
{
    import(m_a, {entry("a1", 6, -25, {{m_b, 25}}, QStringLiteral("Shop"))});
    import(m_b, {entry("b1", 8, 25, {{m_a, -25}}, QStringLiteral("Person"))});
    QCOMPARE(transactionCount(), 1);

    const auto matched = onlyTransaction();
    MyMoneyFileTransaction ft;
    TransactionMatcher().unmatch(matched, matched.splitByAccount(m_b));
    ft.commit();

    QCOMPARE(transactionCount(), 2);
    const auto restored = MyMoneyFile::instance()->transaction(matched.id());
    QCOMPARE(payeeOf(restored.splitByAccount(m_b)), QStringLiteral("Shop"));
    QCOMPARE(restored.postDate(), QDate(2025, 1, 6));
}

void StatementReaderTest::keepsNumberOfTransferInEitherOrder_data()
{
    QTest::addColumn<bool>("numberedFirst");
    QTest::newRow("numbered side first") << true;
    QTest::newRow("numbered side second") << false;
}

// a plain transfer of which only the side in A has a check number
void StatementReaderTest::keepsNumberOfTransferInEitherOrder()
{
    QFETCH(bool, numberedFirst);

    auto numbered = entry("a1", 8, -50, {{m_b, 50}});
    numbered.m_strNumber = QStringLiteral("102");
    const auto other = entry("b1", 8, 50, {{m_a, -50}});

    if (numberedFirst) {
        import(m_a, {numbered});
        import(m_b, {other});
    } else {
        import(m_b, {other});
        import(m_a, {numbered});
    }

    QCOMPARE(transactionCount(), 1);
    QCOMPARE(onlyTransaction().splitByAccount(m_a).number(), QStringLiteral("102"));
}

void StatementReaderTest::unmatchRemovesNumberTakenOver()
{
    auto numbered = entry("a1", 8, -50, {{m_b, 50}});
    numbered.m_strNumber = QStringLiteral("102");
    import(m_b, {entry("b1", 8, 50, {{m_a, -50}})});
    import(m_a, {numbered});

    QCOMPARE(transactionCount(), 1);
    const auto matched = onlyTransaction();
    MyMoneyFileTransaction ft;
    TransactionMatcher().unmatch(matched, matched.splitByAccount(m_a));
    ft.commit();

    // the transaction of B is as before, the one of A has its number again
    QCOMPARE(transactionCount(), 2);
    MyMoneyTransactionFilter filter;
    QList<MyMoneyTransaction> transactions;
    MyMoneyFile::instance()->transactionList(transactions, filter);
    for (const auto& listed : std::as_const(transactions)) {
        const auto transaction = MyMoneyFile::instance()->transaction(listed.id());
        const auto split = transaction.splitByAccount(m_a);
        QCOMPARE(split.number(), (transaction.id() == matched.id()) ? QString() : QStringLiteral("102"));
        QVERIFY(!split.pairs().contains(QStringLiteral("kmm-orig-no-number")));
    }
}

void StatementReaderTest::acceptKeepsNumberTakenOver()
{
    auto numbered = entry("a1", 8, -50, {{m_b, 50}});
    numbered.m_strNumber = QStringLiteral("102");
    import(m_b, {entry("b1", 8, 50, {{m_a, -50}})});
    import(m_a, {numbered});
    acceptMatches();

    QCOMPARE(transactionCount(), 1);
    const auto split = onlyTransaction().splitByAccount(m_a);
    QCOMPARE(split.number(), QStringLiteral("102"));
    QVERIFY(!split.isMatched());
    QVERIFY(!split.pairs().contains(QStringLiteral("kmm-orig-no-number")));
}

void StatementReaderTest::unmatchRemovesNumberOfJoinedTransfer()
{
    importSplit();
    auto transfer = entry("a1", 8, -1850, {{m_b, 1850}});
    transfer.m_strNumber = QStringLiteral("102");
    import(m_a, {transfer});

    QCOMPARE(transactionCount(), 1);
    const auto matched = onlyTransaction();
    QCOMPARE(matched.splitByAccount(m_a).number(), QStringLiteral("102"));

    MyMoneyFileTransaction ft;
    TransactionMatcher().unmatch(matched, matched.splitByAccount(m_a));
    ft.commit();

    QCOMPARE(transactionCount(), 2);
    QVERIFY(MyMoneyFile::instance()->transaction(matched.id()).splitByAccount(m_a).number().isEmpty());
}

QTEST_MAIN(StatementReaderTest)

#include "test-statementreader.moc"
