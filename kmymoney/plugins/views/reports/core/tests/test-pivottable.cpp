/*
    SPDX-FileCopyrightText: 2005-2018 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-FileCopyrightText: 2005-2006 Ace Jones <acejones@users.sourceforge.net>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test-pivottable.h"

#include <QFile>
#include <QList>
#include <QRegularExpression>
#include <QTest>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#include <QTextCodec>
#else
#include <QStringConverter>
#endif

// DOH, mmreport.h uses this without including it!!
#include "kmm_codec.h"
#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyexception.h"
#include "mymoneyinstitution.h"
#include "mymoneypayee.h"
#include "mymoneyprice.h"
#include "mymoneyreport.h"
#include "mymoneyschedule.h"
#include "mymoneysecurity.h"
#include "mymoneysplit.h"
#include "mymoneystatement.h"
#include "mymoneystoragedump.h"
#include "mymoneytag.h"

#include "kmymoneysettings.h"
#include "pivottable.h"
#include "tests/testutilities.h"

using namespace reports;
using namespace test;

QTEST_GUILESS_MAIN(PivotTableTest)

void writeTabletoHTML(const PivotTable& table, const QString& basename = QString())
{
    static unsigned filenumber = 1;
    QString filename;
    if (basename.isEmpty()) {
        filename = QString::fromLatin1("%1/report-%2.html").arg(CMAKE_CURRENT_BINARY_DIR).arg(filenumber, 2, 10, QLatin1Char('0'));
        ++filenumber;
    } else {
        filename = QString::fromLatin1("%1/%2.html").arg(CMAKE_CURRENT_BINARY_DIR).arg(basename);
    }

    QFile g(filename);
    if (g.open(QIODevice::WriteOnly)) {
        QTextStream(&g) << table.renderHTML();
        g.close();
    }
}

void writeTabletoCSV(const PivotTable& table, const QString& basename = QString())
{
    static unsigned filenumber = 1;
    QString filename;
    if (basename.isEmpty()) {
        filename = QString::fromLatin1("%1/report-%2.csv").arg(CMAKE_CURRENT_BINARY_DIR).arg(filenumber, 2, 10, QLatin1Char('0'));
        ++filenumber;
    } else {
        filename = QString::fromLatin1("%1/%2.csv").arg(CMAKE_CURRENT_BINARY_DIR).arg(basename);
    }

    QFile g(filename);
    if (g.open(QIODevice::WriteOnly)) {
        QTextStream(&g) << table.renderCSV();
        g.close();
    }
}

void writeTabletoXML(const PivotTable& table, const QString& basename = QString())
{
    static unsigned filenumber = 1;
    QString filename;
    if (basename.isEmpty()) {
        filename = QString::fromLatin1("%1/report-%2.xml").arg(CMAKE_CURRENT_BINARY_DIR).arg(filenumber, 2, 10, QLatin1Char('0'));
        ++filenumber;
    } else {
        filename = QString::fromLatin1("%1/%2.xml").arg(CMAKE_CURRENT_BINARY_DIR).arg(basename);
    }

    QFile g(filename);
    if (g.open(QIODevice::WriteOnly)) {
        QTextStream(&g) << table.toXml();
        g.close();
    }
}

void writeTable(const PivotTable& table, const QString& basename = QString())
{
    writeTabletoCSV(table, basename);
    writeTabletoHTML(table, basename);
    writeTabletoXML(table, basename);
}

void PivotTableTest::init()
{
    file = MyMoneyFile::instance();
    file->unload();

    MyMoneyFileTransaction ft;
    file->addCurrency(MyMoneySecurity("CAD", "Canadian Dollar", "C$"));
    file->addCurrency(MyMoneySecurity("USD", "US Dollar", "$"));
    file->addCurrency(MyMoneySecurity("JPY", "Japanese Yen", QChar(0x00A5), 1));
    file->addCurrency(MyMoneySecurity("GBP", "British Pound", "#"));
    file->setBaseCurrency(file->currency("USD"));

    MyMoneyPayee payeeTest;
    payeeTest.setName("Test Payee");
    file->addPayee(payeeTest);
    MyMoneyPayee payeeTest2;
    payeeTest2.setName("Thomas Baumgart");
    file->addPayee(payeeTest2);

    acAsset = (MyMoneyFile::instance()->asset().id());
    acLiability = (MyMoneyFile::instance()->liability().id());
    acExpense = (MyMoneyFile::instance()->expense().id());
    acIncome = (MyMoneyFile::instance()->income().id());
    acChecking = makeAccount(QString("Checking Account"), eMyMoney::Account::Type::Checkings, moCheckingOpen, QDate(2004, 5, 15), acAsset);
    acCredit = makeAccount(QString("Credit Card"), eMyMoney::Account::Type::CreditCard, moCreditOpen, QDate(2004, 7, 15), acLiability);
    acSolo = makeAccount(QString("Solo"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 1, 11), acExpense);
    acParent = makeAccount(QString("Parent"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 1, 11), acExpense);
    acChild = makeAccount(QString("Child"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 2, 11), acParent);
    acForeign = makeAccount(QString("Foreign"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 1, 11), acExpense);

    acSecondChild = makeAccount(QString("Second Child"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 2, 11), acParent);
    acGrandChild1 = makeAccount(QString("Grand Child 1"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 2, 11), acChild);
    acGrandChild2 = makeAccount(QString("Grand Child 2"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 2, 11), acChild);

    MyMoneyInstitution i("Bank of the World", "", "", "", "", "", "");
    file->addInstitution(i);
    inBank = i.id();
    ft.commit();
}

void PivotTableTest::cleanup()
{
}

void PivotTableTest::testNetWorthSingle()
{
    try {
        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2004, 7, 1).addDays(-1));
        filter.setName("Net worth single");
        XMLandback(filter);
        PivotTable networth_f(filter);
        writeTable(networth_f, filter.name());

        QVERIFY(networth_f.m_grid["Asset"]["Checking Account"][ReportAccount(acChecking)][eActual][5] == moCheckingOpen);
        QVERIFY(networth_f.m_grid["Asset"]["Checking Account"][ReportAccount(acChecking)][eActual][6] == moCheckingOpen);
        QVERIFY(networth_f.m_grid["Asset"]["Checking Account"].m_total[eActual][5] == moCheckingOpen);
        QVERIFY(networth_f.m_grid.m_total[eActual][0] == moZero);
        QVERIFY(networth_f.m_grid.m_total[eActual][4] == moZero);
        QVERIFY(networth_f.m_grid.m_total[eActual][5] == moCheckingOpen);
        QVERIFY(networth_f.m_grid.m_total[eActual][6] == moCheckingOpen);
    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

void PivotTableTest::testNetWorthOfsetting()
{
    // Test the net worth report to make sure it picks up the opening balance for two
    // accounts opened during the period of the report, one asset & one liability.  Test
    // that it calculates the totals correctly.

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
    XMLandback(filter);
    PivotTable networth_f(filter);
    QVERIFY(networth_f.m_grid["Liability"]["Credit Card"][ReportAccount(acCredit)][eActual][7] == -moCreditOpen);
    QVERIFY(networth_f.m_grid.m_total[eActual][0] == moZero);
    QVERIFY(networth_f.m_grid.m_total[eActual][12] == moCheckingOpen + moCreditOpen);
}

void PivotTableTest::testNetWorthOpeningPrior()
{
    // Test the net worth report to make sure it's picking up opening balances PRIOR to
    // the period of the report.

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2005, 8, 1), QDate(2005, 12, 31));
    filter.setName("Net Worth Opening Prior 1");
    XMLandback(filter);
    PivotTable networth_f(filter);
    writeTable(networth_f, filter.name());

    QVERIFY(networth_f.m_grid["Liability"]["Credit Card"].m_total[eActual][0] == -moCreditOpen);
    QVERIFY(networth_f.m_grid["Asset"]["Checking Account"].m_total[eActual][0] == moCheckingOpen);
    QVERIFY(networth_f.m_grid.m_total[eActual][0] == moCheckingOpen + moCreditOpen);
    QVERIFY(networth_f.m_grid.m_total[eActual][1] == moCheckingOpen + moCreditOpen);

    // Test the net worth report to make sure that transactions prior to the report
    // period are included in the opening balance

    TransactionHelper t1(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acChecking, acChild);

    filter.setName("Net Worth Opening Prior 2");
    PivotTable networth_f2(filter);
    writeTable(networth_f2, filter.name());

    MyMoneyMoney m1 = (networth_f2.m_grid["Liability"]["Credit Card"].m_total[eActual][1]);
    MyMoneyMoney m2 = (-moCreditOpen + moParent);

    QVERIFY((networth_f2.m_grid["Liability"]["Credit Card"].m_total[eActual][1]) == (-moCreditOpen + moParent));
    QVERIFY(networth_f2.m_grid["Asset"]["Checking Account"].m_total[eActual][1] == moCheckingOpen - moChild);
    QVERIFY(networth_f2.m_grid.m_total[eActual][1] == moCheckingOpen + moCreditOpen - moChild - moParent);
}

void PivotTableTest::testNetWorthDateFilter()
{
    // Test a net worth report whose period is prior to the time any accounts are open,
    // so the report should be zero.

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2004, 2, 1).addDays(-1));
    XMLandback(filter);
    PivotTable networth_f(filter);
    QVERIFY(networth_f.m_grid.m_total[eActual][1] == moZero);
}

void PivotTableTest::testNetWorthOpening()
{
    MyMoneyMoney openingBalance(12000000);
    auto acBasicAccount = makeAccount(QString("Basic Account"), eMyMoney::Account::Type::Checkings, openingBalance, QDate(2016, 1, 1), acAsset);
    auto ctBasicIncome = makeAccount(QString("Basic Income"), eMyMoney::Account::Type::Income, MyMoneyMoney(), QDate(2016, 1, 1), acIncome);
    auto ctBasicExpense = makeAccount(QString("Basic Expense"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2016, 1, 1), acExpense);

    TransactionHelper t1(QDate(2016, 7, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-6200000), acBasicAccount, ctBasicIncome);
    TransactionHelper t2(QDate(2016, 8, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-200000), acBasicAccount, ctBasicIncome);
    TransactionHelper t3(QDate(2016, 9, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-200000), acBasicAccount, ctBasicIncome);
    TransactionHelper t4(QDate(2016, 10, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t5(QDate(2016, 11, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t6(QDate(2016, 12, 1),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(100000),
                         acBasicAccount,
                         ctBasicExpense);
    TransactionHelper t7(QDate(2017, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t8(QDate(2017, 2, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t9(QDate(2017, 3, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t10(QDate(2017, 4, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t11(QDate(2017, 5, 1),
                          MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                          MyMoneyMoney(4500000),
                          acBasicAccount,
                          ctBasicExpense);
    TransactionHelper t12(QDate(2017, 6, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);
    TransactionHelper t13(QDate(2017, 7, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-100000), acBasicAccount, ctBasicIncome);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2016, 1, 1), QDate(2017, 12, 31));
    filter.addAccount(acBasicAccount);
    filter.setName("Networth opening 1");
    XMLandback(filter);
    PivotTable nt_opening1(filter);
    writeTable(nt_opening1, filter.name());

    QCOMPARE(nt_opening1.m_grid["Asset"]["Basic Account"][ReportAccount(acBasicAccount)][eActual][0].toDouble(),
             openingBalance.toDouble()); // opening value on 1st Jan 2016 is 12000000, but before that i.e. 31st Dec 2015 opening value is 0
    for (auto i = 1; i <= 6; ++i)
        QCOMPARE(nt_opening1.m_grid["Asset"]["Basic Account"][ReportAccount(acBasicAccount)][eActual][i].toDouble(), openingBalance.toDouble());
    QCOMPARE(nt_opening1.m_grid["Asset"]["Basic Account"][ReportAccount(acBasicAccount)][eActual][7].toDouble(),
             (openingBalance + MyMoneyMoney(6200000)).toDouble());
    QCOMPARE(nt_opening1.m_grid["Asset"]["Basic Account"][ReportAccount(acBasicAccount)][eActual][12].toDouble(),
             MyMoneyMoney(18700000).toDouble()); // value after t6 transaction

    filter.setDateFilter(QDate(2017, 1, 1), QDate(2017, 12, 31));
    filter.setName("Networth opening 2");
    XMLandback(filter);
    PivotTable nt_opening2(filter);
    writeTable(nt_opening2, filter.name());

    QCOMPARE(nt_opening2.m_grid["Asset"]["Basic Account"][ReportAccount(acBasicAccount)][eActual][0].toDouble(),
             MyMoneyMoney(18700000).toDouble()); // opening value is equal to the value after t6 transaction
    QCOMPARE(nt_opening2.m_grid["Asset"]["Basic Account"][ReportAccount(acBasicAccount)][eActual][12].toDouble(), MyMoneyMoney(14800000).toDouble());
}

void PivotTableTest::testSpendingEmpty()
{
    // test a spending report with no entries

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    XMLandback(filter);
    PivotTable spending_f1(filter);
    QVERIFY(spending_f1.m_grid.m_total[eActual].m_total == moZero);

    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    PivotTable spending_f2(filter);
    QVERIFY(spending_f2.m_grid.m_total[eActual].m_total == moZero);
}

void PivotTableTest::testSingleTransaction()
{
    // Test a single transaction
    TransactionHelper t(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.setName("Spending with Single Transaction");
    XMLandback(filter);
    PivotTable spending_f(filter);
    writeTable(spending_f, filter.name());

    QVERIFY(spending_f.m_grid["Expense"]["Solo"][ReportAccount(acSolo)][eActual][1] == moSolo);
    QVERIFY(spending_f.m_grid["Expense"]["Solo"].m_total[eActual][1] == moSolo);
    QVERIFY(spending_f.m_grid["Expense"]["Solo"].m_total[eActual][0] == moZero);
    QVERIFY(spending_f.m_grid.m_total[eActual][1] == (-moSolo));
    QVERIFY(spending_f.m_grid.m_total[eActual].m_total == (-moSolo));

    filter.clearTransactionFilter();
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    XMLandback(filter);
    PivotTable networth_f(filter);
    QVERIFY(networth_f.m_grid["Asset"]["Checking Account"].m_total[eActual][2] == (moCheckingOpen - moSolo));
}

void PivotTableTest::testSubAccount()
{
    // Test a sub-account with a value, under an account with a value

    TransactionHelper t1(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.setDetailLevel(eMyMoney::Report::DetailLevel::All);
    filter.setName("Spending with Sub-Account");
    XMLandback(filter);
    PivotTable spending_f(filter);
    writeTable(spending_f, filter.name());

    QVERIFY(spending_f.m_grid["Expense"]["Parent"][ReportAccount(acParent)][eActual][2] == moParent);
    QVERIFY(spending_f.m_grid["Expense"]["Parent"][ReportAccount(acChild)][eActual][2] == moChild);
    QVERIFY(spending_f.m_grid["Expense"]["Parent"].m_total[eActual][2] == moParent + moChild);
    QVERIFY(spending_f.m_grid["Expense"]["Parent"].m_total[eActual][1] == moZero);
    QVERIFY(spending_f.m_grid["Expense"]["Parent"].m_total[eActual].m_total == moParent + moChild);
    QVERIFY(spending_f.m_grid.m_total[eActual][2] == (-moParent - moChild));
    QVERIFY(spending_f.m_grid.m_total[eActual].m_total == (-moParent - moChild));

    filter.clearTransactionFilter();
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.setName("Net Worth with Sub-Account");
    XMLandback(filter);
    PivotTable networth_f(filter);
    writeTable(networth_f, filter.name());

    QVERIFY(networth_f.m_grid["Liability"]["Credit Card"].m_total[eActual][3] == moParent + moChild - moCreditOpen);
    QVERIFY(networth_f.m_grid.m_total[eActual][4] == -moParent - moChild + moCreditOpen + moCheckingOpen);
}

void PivotTableTest::testFilterIEvsIE()
{
    // Test that removing an income/spending account will remove the entry from an income/spending report
    TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.addCategory(acChild);
    filter.addCategory(acSolo);
    XMLandback(filter);
    PivotTable spending_f(filter);

    QVERIFY(spending_f.m_grid["Expense"]["Parent"].m_total[eActual][2] == moChild);
    QVERIFY(spending_f.m_grid["Expense"].m_total[eActual][1] == moSolo);
    QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moSolo - moChild);
}

void PivotTableTest::testFilterALvsAL()
{
    // Test that removing an asset/liability account will remove the entry from an asset/liability report
    TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.addAccount(acChecking);
    filter.addCategory(acChild);
    filter.addCategory(acSolo);
    XMLandback(filter);
    PivotTable networth_f(filter);
    QVERIFY(networth_f.m_grid.m_total[eActual][2] == -moSolo + moCheckingOpen);
}

void PivotTableTest::testFilterALvsIE()
{
    // Test that removing an asset/liability account will remove the entry from an income/spending report
    TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

    MyMoneyReport filter(QLatin1String("fake-id"));
    QList<MyMoneyTransaction> list;
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.addAccount(acChecking);
    file->transactionList(list, filter);
    QVERIFY(list.count() == 1);

    XMLandback(filter);
    PivotTable spending_f(filter);

    QVERIFY(spending_f.m_grid["Expense"].m_total[eActual][2] == moZero);
    QVERIFY(spending_f.m_grid["Expense"].m_total[eActual][1] == moSolo);
    QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moSolo);
}

void PivotTableTest::testFilterAllvsIE()
{
    // Test that removing an asset/liability account AND an income/expense
    // category will remove the entry from an income/spending report
    TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.addAccount(acCredit);
    filter.addCategory(acChild);
    PivotTable spending_f(filter);

    QVERIFY(spending_f.m_grid["Expense"].m_total[eActual][1] == moZero);
    QVERIFY(spending_f.m_grid["Expense"].m_total[eActual][2] == moChild);
    QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moChild);
}

void PivotTableTest::testFilterBasics()
{
    // Test that the filters are operating the way that the reports expect them to
    TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);
    TransactionHelper t4(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

    QList<MyMoneyTransaction> list;
    MyMoneyTransactionFilter filter;
    filter.clear();
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.addCategory(acSolo);
    filter.setReportAllSplits(false);
    filter.setConsiderCategory(true);

    file->transactionList(list, filter);
    QCOMPARE(list.count(), 1);

    filter.addCategory(acParent);

    file->transactionList(list, filter);
    QCOMPARE(list.count(), 3);

    filter.addAccount(acChecking);

    file->transactionList(list, filter);
    QCOMPARE(list.count(), 1);

    filter.clear();
    filter.setDateFilter(QDate(2004, 9, 1), QDate(2005, 1, 1).addDays(-1));
    filter.addCategory(acParent);
    filter.addAccount(acCredit);
    filter.setReportAllSplits(false);
    filter.setConsiderCategory(true);

    file->transactionList(list, filter);
    QCOMPARE(list.count(), 2);
}

void PivotTableTest::testMultipleCurrencies()
{
    MyMoneyMoney moCanOpening(0.0, 10);
    MyMoneyMoney moJpyOpening(0.0, 10);
    MyMoneyMoney moCanPrice(0.75, 100);
    MyMoneyMoney moJpyPrice(0.010, 1000);
    MyMoneyMoney moJpyPrice2(0.011, 1000);
    MyMoneyMoney moJpyPrice3(0.014, 1000);
    MyMoneyMoney moJpyPrice4(0.0395, 10000);
    MyMoneyMoney moCanTransaction(100.0, 10);
    MyMoneyMoney moJpyTransaction(100.0, 10);

    const QString canChecking =
        makeAccount(QString("Canadian Checking"), eMyMoney::Account::Type::Checkings, moCanOpening, QDate(2003, 11, 15), acAsset, "CAD");
    const QString jpyChecking =
        makeAccount(QString("Japanese Checking"), eMyMoney::Account::Type::Checkings, moJpyOpening, QDate(2003, 11, 15), acAsset, "JPY");
    const QString canCash = makeAccount(QString("Canadian"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 2, 11), acForeign, "CAD");
    const QString jpyCash = makeAccount(QString("Japanese"), eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2004, 2, 11), acForeign, "JPY");

    makePrice("CAD", QDate(2004, 1, 1), MyMoneyMoney(moCanPrice));
    makePrice("JPY", QDate(2004, 1, 1), MyMoneyMoney(moJpyPrice));
    makePrice("JPY", QDate(2004, 5, 1), MyMoneyMoney(moJpyPrice2));
    makePrice("JPY", QDate(2004, 6, 30), MyMoneyMoney(moJpyPrice3));
    makePrice("JPY", QDate(2004, 7, 15), MyMoneyMoney(moJpyPrice4));

    TransactionHelper t1(QDate(2004, 2, 20),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(moJpyTransaction),
                         jpyChecking,
                         jpyCash,
                         "JPY");
    TransactionHelper t2(QDate(2004, 3, 20),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(moJpyTransaction),
                         jpyChecking,
                         jpyCash,
                         "JPY");
    TransactionHelper t3(QDate(2004, 4, 20),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(moJpyTransaction),
                         jpyChecking,
                         jpyCash,
                         "JPY");
    TransactionHelper t4(QDate(2004, 2, 20),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(moCanTransaction),
                         canChecking,
                         canCash,
                         "CAD");
    TransactionHelper t5(QDate(2004, 3, 20),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(moCanTransaction),
                         canChecking,
                         canCash,
                         "CAD");
    TransactionHelper t6(QDate(2004, 4, 20),
                         MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                         MyMoneyMoney(moCanTransaction),
                         canChecking,
                         canCash,
                         "CAD");

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
    filter.setDetailLevel(eMyMoney::Report::DetailLevel::All);
    filter.setConvertCurrency(true);
    filter.setName("Multiple Currency Spending Rerport (with currency conversion)");
    XMLandback(filter);
    PivotTable spending_f(filter);
    writeTable(spending_f, filter.name());

    // test single foreign currency
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"][ReportAccount(canCash)][eActual][1] == (moCanTransaction * moCanPrice));
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"][ReportAccount(canCash)][eActual][2] == (moCanTransaction * moCanPrice));
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"][ReportAccount(canCash)][eActual][3] == (moCanTransaction * moCanPrice));

    // test multiple foreign currencies under a common parent
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"][ReportAccount(jpyCash)][eActual][1] == (moJpyTransaction * moJpyPrice));
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"][ReportAccount(jpyCash)][eActual][2] == (moJpyTransaction * moJpyPrice));
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"][ReportAccount(jpyCash)][eActual][3] == (moJpyTransaction * moJpyPrice));
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"].m_total[eActual][1] == (moJpyTransaction * moJpyPrice + moCanTransaction * moCanPrice));
    QVERIFY(spending_f.m_grid["Expense"]["Foreign"].m_total[eActual].m_total
            == (moJpyTransaction * moJpyPrice + moCanTransaction * moCanPrice + moJpyTransaction * moJpyPrice + moCanTransaction * moCanPrice
                + moJpyTransaction * moJpyPrice + moCanTransaction * moCanPrice));

    // Test the report type where we DO NOT convert the currency
    filter.setConvertCurrency(false);
    filter.setDetailLevel(eMyMoney::Report::DetailLevel::All);
    filter.setName("Multiple Currency Spending Report (WITHOUT currency conversion)");
    XMLandback(filter);
    PivotTable spending_fnc(filter);
    writeTable(spending_fnc, filter.name());

    QVERIFY(spending_fnc.m_grid["Expense"]["Foreign"][ReportAccount(canCash)][eActual][1] == (moCanTransaction));
    QVERIFY(spending_fnc.m_grid["Expense"]["Foreign"][ReportAccount(canCash)][eActual][2] == (moCanTransaction));
    QVERIFY(spending_fnc.m_grid["Expense"]["Foreign"][ReportAccount(canCash)][eActual][3] == (moCanTransaction));
    QVERIFY(spending_fnc.m_grid["Expense"]["Foreign"][ReportAccount(jpyCash)][eActual][1] == (moJpyTransaction));
    QVERIFY(spending_fnc.m_grid["Expense"]["Foreign"][ReportAccount(jpyCash)][eActual][2] == (moJpyTransaction));
    QVERIFY(spending_fnc.m_grid["Expense"]["Foreign"][ReportAccount(jpyCash)][eActual][3] == (moJpyTransaction));

    filter.setConvertCurrency(true);
    filter.clearTransactionFilter();
    filter.setName("Multiple currency net worth");
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
    XMLandback(filter);
    PivotTable networth_f(filter);
    writeTable(networth_f, filter.name());

    // test single foreign currency
    QVERIFY(networth_f.m_grid["Asset"]["Canadian Checking"][ReportAccount(canChecking)][eActual][1] == (moCanOpening * moCanPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Canadian Checking"][ReportAccount(canChecking)][eActual][2] == ((moCanOpening - moCanTransaction) * moCanPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Canadian Checking"][ReportAccount(canChecking)][eActual][3]
            == ((moCanOpening - moCanTransaction - moCanTransaction) * moCanPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Canadian Checking"][ReportAccount(canChecking)][eActual][4]
            == ((moCanOpening - moCanTransaction - moCanTransaction - moCanTransaction) * moCanPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Canadian Checking"][ReportAccount(canChecking)][eActual][12]
            == ((moCanOpening - moCanTransaction - moCanTransaction - moCanTransaction) * moCanPrice));

    // test Stable currency price, fluctuating account balance
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][1] == (moJpyOpening * moJpyPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][2] == ((moJpyOpening - moJpyTransaction) * moJpyPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][3]
            == ((moJpyOpening - moJpyTransaction - moJpyTransaction) * moJpyPrice));
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][4]
            == ((moJpyOpening - moJpyTransaction - moJpyTransaction - moJpyTransaction) * moJpyPrice));

    // test Fluctuating currency price, stable account balance
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][5]
            == ((moJpyOpening - moJpyTransaction - moJpyTransaction - moJpyTransaction) * moJpyPrice2));
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][6]
            == ((moJpyOpening - moJpyTransaction - moJpyTransaction - moJpyTransaction) * moJpyPrice3));
    QVERIFY(networth_f.m_grid["Asset"]["Japanese Checking"][ReportAccount(jpyChecking)][eActual][7]
            == ((moJpyOpening - moJpyTransaction - moJpyTransaction - moJpyTransaction) * moJpyPrice4));

    // test multiple currencies totalled up
    QVERIFY(networth_f.m_grid["Asset"].m_total[eActual][4]
            == ((moCanOpening - moCanTransaction - moCanTransaction - moCanTransaction) * moCanPrice)
                + ((moJpyOpening - moJpyTransaction - moJpyTransaction - moJpyTransaction) * moJpyPrice));
    QVERIFY(networth_f.m_grid["Asset"].m_total[eActual][5]
            == ((moCanOpening - moCanTransaction - moCanTransaction - moCanTransaction) * moCanPrice)
                + ((moJpyOpening - moJpyTransaction - moJpyTransaction - moJpyTransaction) * moJpyPrice2) + moCheckingOpen);
}

void PivotTableTest::testAdvancedFilter()
{
    // test more advanced filtering capabilities

    // amount
    {
        TransactionHelper t1(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
        filter.setAmountFilter(moChild, moChild);
        XMLandback(filter);
        PivotTable spending_f(filter);
        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moChild);
    }

    // payee (specific)
    {
        TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);
        TransactionHelper
            t4(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moThomas, acCredit, acParent, QString(), "Thomas Baumgart");

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
        filter.addPayee(MyMoneyFile::instance()->payeeByName("Thomas Baumgart").id());
        filter.setName("Spending with Payee Filter");
        XMLandback(filter);
        PivotTable spending_f(filter);
        writeTable(spending_f, filter.name());

        QVERIFY(spending_f.m_grid["Expense"]["Parent"][ReportAccount(acParent)][eActual][10] == moThomas);
        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moThomas);
    }
    // payee (no payee)
    {
        TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);
        TransactionHelper
            t4(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moNoPayee, acCredit, acParent, QString(), QString());

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
        filter.addPayee(QString());
        XMLandback(filter);
        PivotTable spending_f(filter);
        QVERIFY(spending_f.m_grid["Expense"]["Parent"][ReportAccount(acParent)][eActual][10] == moNoPayee);
        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moNoPayee);
    }

    // text
    {
        TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);
        TransactionHelper
            t4(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moThomas, acCredit, acParent, QString(), "Thomas Baumgart");

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
        filter.setTextFilter(QRegularExpression("Thomas"), false, false);
        XMLandback(filter);
        PivotTable spending_f(filter);
    }

    // type (payment, deposit, transfer)
    {
        TransactionHelper t1(QDate(2004, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2(QDate(2004, 2, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), -moParent1, acCredit, acParent);
        TransactionHelper t3(QDate(2004, 11, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Transfer), moChild, acCredit, acChecking);

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.addType((int)eMyMoney::TransactionFilter::Type::Payments);
        XMLandback(filter);
        PivotTable spending_f(filter);

        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moSolo);

        filter.clearTransactionFilter();
        filter.addType((int)eMyMoney::TransactionFilter::Type::Deposits);
        XMLandback(filter);
        PivotTable spending_f2(filter);

        QVERIFY(spending_f2.m_grid.m_total[eActual].m_total == moParent1);

        filter.clearTransactionFilter();
        filter.addType((int)eMyMoney::TransactionFilter::Type::Transfers);
        XMLandback(filter);
        PivotTable spending_f3(filter);

        QVERIFY(spending_f3.m_grid.m_total[eActual].m_total == moZero);

        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2004, 12, 31));
        XMLandback(filter);
        PivotTable networth_f4(filter);

        QVERIFY(networth_f4.m_grid["Asset"].m_total[eActual][11] == moCheckingOpen + moChild);
        QVERIFY(networth_f4.m_grid["Liability"].m_total[eActual][11] == -moCreditOpen + moChild);
        QVERIFY(networth_f4.m_grid.m_total[eActual][9] == moCheckingOpen + moCreditOpen);
        QVERIFY(networth_f4.m_grid.m_total[eActual][10] == moCheckingOpen + moCreditOpen);
    }

    // state (reconciled, cleared, not)
    {
        TransactionHelper t1(QDate(2004, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2(QDate(2004, 2, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3(QDate(2004, 3, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);
        TransactionHelper t4(QDate(2004, 4, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

        QList<MyMoneySplit> splits = t1.splits();
        splits[0].setReconcileFlag(eMyMoney::Split::State::Cleared);
        splits[1].setReconcileFlag(eMyMoney::Split::State::Cleared);
        t1.modifySplit(splits[0]);
        t1.modifySplit(splits[1]);
        t1.update();

        splits.clear();
        splits = t2.splits();
        splits[0].setReconcileFlag(eMyMoney::Split::State::Reconciled);
        splits[1].setReconcileFlag(eMyMoney::Split::State::Reconciled);
        t2.modifySplit(splits[0]);
        t2.modifySplit(splits[1]);
        t2.update();

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
        filter.addState((int)eMyMoney::TransactionFilter::State::Cleared);
        XMLandback(filter);
        PivotTable spending_f(filter);

        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moSolo);

        filter.addState((int)eMyMoney::TransactionFilter::State::Reconciled);
        XMLandback(filter);
        PivotTable spending_f2(filter);

        QVERIFY(spending_f2.m_grid.m_total[eActual].m_total == -moSolo - moParent1);

        filter.clearTransactionFilter();
        filter.addState((int)eMyMoney::TransactionFilter::State::NotReconciled);
        XMLandback(filter);
        PivotTable spending_f3(filter);

        QVERIFY(spending_f3.m_grid.m_total[eActual].m_total == -moChild - moParent2);
    }

    // number
    {
        TransactionHelper t1(QDate(2004, 10, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);
        TransactionHelper t4(QDate(2004, 11, 7), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moChild, acCredit, acChild);

        QList<MyMoneySplit> splits = t1.splits();
        splits[0].setNumber("1");
        splits[1].setNumber("1");
        t1.modifySplit(splits[0]);
        t1.modifySplit(splits[1]);
        t1.update();

        splits.clear();
        splits = t2.splits();
        splits[0].setNumber("2");
        splits[1].setNumber("2");
        t2.modifySplit(splits[0]);
        t2.modifySplit(splits[1]);
        t2.update();

        splits.clear();
        splits = t3.splits();
        splits[0].setNumber("3");
        splits[1].setNumber("3");
        t3.modifySplit(splits[0]);
        t3.modifySplit(splits[1]);
        t3.update();

        splits.clear();
        splits = t2.splits();
        splits[0].setNumber("4");
        splits[1].setNumber("4");
        t4.modifySplit(splits[0]);
        t4.modifySplit(splits[1]);
        t4.update();

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
        filter.setNumberFilter("1", "3");
        XMLandback(filter);
        PivotTable spending_f(filter);
        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moSolo - moParent1 - moParent2);
    }

    // blank dates
    {
        TransactionHelper t1y1(QDate(2003, 10, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2y1(QDate(2003, 11, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3y1(QDate(2003, 12, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

        TransactionHelper t1y2(QDate(2004, 4, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2y2(QDate(2004, 5, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3y2(QDate(2004, 6, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

        TransactionHelper t1y3(QDate(2005, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
        TransactionHelper t2y3(QDate(2005, 5, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
        TransactionHelper t3y3(QDate(2005, 9, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
        filter.setDateFilter(QDate(), QDate(2004, 7, 1));
        XMLandback(filter);
        PivotTable spending_f(filter);
        QVERIFY(spending_f.m_grid.m_total[eActual].m_total == -moSolo - moParent1 - moParent2 - moSolo - moParent1 - moParent2);

        filter.clearTransactionFilter();
        XMLandback(filter);
        PivotTable spending_f2(filter);
        QVERIFY(spending_f2.m_grid.m_total[eActual].m_total
                == -moSolo - moParent1 - moParent2 - moSolo - moParent1 - moParent2 - moSolo - moParent1 - moParent2);
    }
}

void PivotTableTest::testCategoryTagFilter_data()
{
    QTest::addColumn<int>("tagSelection");
    QTest::addColumn<int>("firstYear");
    QTest::addColumn<int>("secondYear");

    QTest::newRow("Summer holidays") << 1 << 62 << 65;
    QTest::newRow("School") << 2 << 73 << 65;
    QTest::newRow("both-tags") << 3 << 128 << 130;
    QTest::newRow("without-tags") << 4 << 33 << 30;
    QTest::newRow("no-tag-filter") << 0 << 161 << 160;
    QTest::newRow("unused-tag") << 5 << 0 << 0;
}

void PivotTableTest::testCategoryTagFilter()
{
    QFETCH(int, tagSelection);
    QFETCH(int, firstYear);
    QFETCH(int, secondYear);

    MyMoneyTag summerHolidays;
    summerHolidays.setName(QStringLiteral("Summer holidays"));
    MyMoneyTag school;
    school.setName(QStringLiteral("School"));
    MyMoneyTag unused;
    unused.setName(QStringLiteral("Unused"));
    {
        MyMoneyFileTransaction ft;
        file->addTag(summerHolidays);
        file->addTag(school);
        file->addTag(unused);
        ft.commit();
    }

    auto addExpense = [&](const QDate& date, const QList<int>& amounts, const QList<QStringList>& tags, const QStringList& categories, bool accountTag = false) {
        MyMoneyFileTransaction ft;
        MyMoneyTransaction transaction;
        transaction.setPostDate(date);
        transaction.setCommodity(file->baseCurrency().id());
        MyMoneyMoney total;
        for (int i = 0; i < amounts.size(); ++i) {
            MyMoneySplit split;
            split.setAccountId(categories.at(i));
            split.setValue(MyMoneyMoney(amounts.at(i)));
            split.setShares(split.value());
            if (!accountTag)
                split.setTagIdList(tags.at(i));
            transaction.addSplit(split);
            total += split.value();
        }
        MyMoneySplit bank;
        bank.setAccountId(acChecking);
        bank.setValue(-total);
        bank.setShares(-total);
        if (accountTag)
            bank.setTagIdList(tags.first());
        transaction.addSplit(bank);
        file->addTransaction(transaction);
        ft.commit();
    };

    addExpense(QDate(2004, 8, 7), {38}, {{summerHolidays.id()}}, {acSolo});
    addExpense(QDate(2005, 8, 7), {42}, {{summerHolidays.id()}}, {acSolo});
    addExpense(QDate(2004, 8, 8), {55}, {{school.id()}}, {acSolo});
    addExpense(QDate(2005, 8, 8), {65}, {{school.id()}}, {acSolo});
    addExpense(QDate(2004, 8, 9), {20}, {{}}, {acSolo});
    addExpense(QDate(2005, 8, 9), {30}, {{}}, {acSolo});
    // When the report includes only acSolo, "School" counts 7 + 11 and "Summer holidays" counts 7.
    addExpense(QDate(2004, 8, 10), {7, 11, 13, 29}, {{summerHolidays.id(), school.id()}, {school.id()}, {}, {summerHolidays.id()}},
               {acSolo, acSolo, acSolo, acParent});
    // If only the bank split has the holiday tag, the full expense should count.
    addExpense(QDate(2004, 8, 11), {17}, {{summerHolidays.id()}}, {acSolo}, true);
    addExpense(QDate(2005, 8, 11), {23}, {{summerHolidays.id()}}, {acSolo}, true);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setColumnType(eMyMoney::Report::ColumnType::Years);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 12, 31));
    filter.addCategory(acSolo);
    filter.addAccount(acChecking);
    if (tagSelection == 1 || tagSelection == 3)
        filter.addTag(summerHolidays.id());
    if (tagSelection == 2 || tagSelection == 3)
        filter.addTag(school.id());
    if (tagSelection == 4)
        filter.addTag(QString());
    if (tagSelection == 5)
        filter.addTag(unused.id());
    XMLandback(filter);

    PivotTable table(filter);
    const auto& totals = table.m_grid.m_total[eActual];
    QCOMPARE(totals[0], MyMoneyMoney(-firstYear));
    QCOMPARE(totals[1], MyMoneyMoney(-secondYear));
    QCOMPARE(totals.m_total, MyMoneyMoney(-firstYear - secondYear));
}

Q_DECLARE_METATYPE(MyMoneyTransactionFilter::FilterSet)

void PivotTableTest::testCategoryTagFilterIsolation_data()
{
    using FilterSet = MyMoneyTransactionFilter::FilterSet;

    // If a filter does not match the bank split, exclude the transaction even when the category tag matches.
    QTest::addColumn<FilterSet>("matchingFilters");
    QTest::addColumn<FilterSet>("nonMatchingFilters");
    QTest::addColumn<bool>("withTags");
    QTest::addColumn<int>("expected");

    const FilterSet none;
    const FilterSet payee = MyMoneyTransactionFilter::payeeFilterActive;
    const FilterSet state = MyMoneyTransactionFilter::stateFilterActive;
    const FilterSet number = MyMoneyTransactionFilter::nrFilterActive;
    const FilterSet type = MyMoneyTransactionFilter::typeFilterActive;

    for (bool withTags : {false, true}) {
        const auto prefix = withTags ? "tag-" : "no-tag-";
        const int total = withTags ? 55 : 110;
        QTest::addRow("%spayee-bank", prefix) << payee << none << withTags << total;
        QTest::addRow("%spayee-category", prefix) << none << payee << withTags << 0;
        QTest::addRow("%sreconciled-bank", prefix) << state << none << withTags << total;
        QTest::addRow("%sunreconciled-category", prefix) << none << state << withTags << 0;
        QTest::addRow("%snumber-bank", prefix) << number << none << withTags << total;
        QTest::addRow("%snumber-category", prefix) << none << number << withTags << 0;
        QTest::addRow("%spayments", prefix) << type << none << withTags << total;
        QTest::addRow("%sdeposits", prefix) << none << type << withTags << 0;
        QTest::addRow("%scombined-bank", prefix) << (payee | state | number | type) << none << withTags << total;
        QTest::addRow("%scombined-mismatch", prefix) << state << payee << withTags << 0;
    }
}

void PivotTableTest::testCategoryTagFilterIsolation()
{
    QFETCH(MyMoneyTransactionFilter::FilterSet, matchingFilters);
    QFETCH(MyMoneyTransactionFilter::FilterSet, nonMatchingFilters);
    QFETCH(bool, withTags);
    QFETCH(int, expected);

    const auto bankPayee = file->payeeByName(QStringLiteral("Test Payee")).id();
    const auto categoryPayee = file->payeeByName(QStringLiteral("Thomas Baumgart")).id();
    MyMoneyTag summerHolidays, school;
    summerHolidays.setName(QStringLiteral("Summer holidays"));
    school.setName(QStringLiteral("School"));
    {
        MyMoneyFileTransaction ft;
        file->addTag(summerHolidays);
        file->addTag(school);
        // Give the two splits different payees, states and numbers so the test can tell which split matched.
        for (int amount : {38, 17, 55}) {
            MyMoneyTransaction transaction;
            transaction.setPostDate(QDate(2004, 8, 7));
            transaction.setCommodity(file->baseCurrency().id());
            MyMoneySplit bank, category;
            bank.setAccountId(acChecking);
            bank.setValue(MyMoneyMoney(-amount));
            bank.setShares(bank.value());
            bank.setPayeeId(bankPayee);
            bank.setReconcileFlag(eMyMoney::Split::State::Reconciled);
            bank.setReconcileDate(transaction.postDate());
            bank.setNumber(QStringLiteral("123"));
            category.setAccountId(acSolo);
            category.setValue(MyMoneyMoney(amount));
            category.setShares(category.value());
            category.setPayeeId(categoryPayee);
            category.setNumber(QStringLiteral("456"));
            if (amount == 17)
                bank.setTagIdList({summerHolidays.id()});
            else
                category.setTagIdList({amount == 38 ? summerHolidays.id() : school.id()});
            transaction.addSplit(bank);
            transaction.addSplit(category);
            file->addTransaction(transaction);
        }
        ft.commit();
    }

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2004, 12, 31));
    filter.addAccount(acChecking);
    filter.addCategory(acSolo);
    if (withTags)
        filter.addTag(summerHolidays.id());

    const auto filters = matchingFilters | nonMatchingFilters;
    if (filters.testFlag(MyMoneyTransactionFilter::payeeFilterActive))
        filter.addPayee(matchingFilters.testFlag(MyMoneyTransactionFilter::payeeFilterActive) ? bankPayee : categoryPayee);
    if (filters.testFlag(MyMoneyTransactionFilter::stateFilterActive)) {
        using eMyMoney::TransactionFilter::State;
        const auto state = matchingFilters.testFlag(MyMoneyTransactionFilter::stateFilterActive) ? State::Reconciled : State::NotReconciled;
        filter.addState(static_cast<int>(state));
    }
    if (filters.testFlag(MyMoneyTransactionFilter::nrFilterActive)) {
        const auto number = matchingFilters.testFlag(MyMoneyTransactionFilter::nrFilterActive) ? QStringLiteral("123") : QStringLiteral("456");
        filter.setNumberFilter(number, number);
    }
    if (filters.testFlag(MyMoneyTransactionFilter::typeFilterActive)) {
        using eMyMoney::TransactionFilter::Type;
        const auto type = matchingFilters.testFlag(MyMoneyTransactionFilter::typeFilterActive) ? Type::Payments : Type::Deposits;
        filter.addType(static_cast<int>(type));
    }
    XMLandback(filter);
    PivotTable table(filter);
    QCOMPARE(table.m_grid.m_total[eActual].m_total, MyMoneyMoney(-expected));
}

void PivotTableTest::testCategoryTagFilterSchedulesAndTransfers_data()
{
    QTest::addColumn<bool>("scheduled");
    QTest::addColumn<int>("tagSelection");
    QTest::addColumn<int>("expected");
    for (bool scheduled : {false, true}) {
        const auto prefix = scheduled ? "schedule-" : "transfer-";
        QTest::addRow("%sno-filter", prefix) << scheduled << 0 << 113;
        QTest::addRow("%sSummer holidays", prefix) << scheduled << 1 << 38;
        QTest::addRow("%swithout-tags", prefix) << scheduled << 2 << 20;
    }
}

void PivotTableTest::testCategoryTagFilterSchedulesAndTransfers()
{
    QFETCH(bool, scheduled);
    QFETCH(int, tagSelection);
    QFETCH(int, expected);

    const auto date = QDate::currentDate().addDays(30);
    const auto payee = file->payeeByName(QStringLiteral("Test Payee")).id();
    MyMoneyTag summerHolidays, school;
    summerHolidays.setName(QStringLiteral("Summer holidays"));
    school.setName(QStringLiteral("School"));
    {
        MyMoneyFileTransaction ft;
        file->addTag(summerHolidays);
        file->addTag(school);
        for (int amount : {38, 55, 20}) {
            MyMoneyTransaction transaction;
            transaction.setPostDate(date);
            transaction.setCommodity(file->baseCurrency().id());
            MyMoneySplit bank, counter;
            bank.setAccountId(acChecking);
            bank.setValue(MyMoneyMoney(-amount));
            bank.setShares(bank.value());
            bank.setPayeeId(payee);
            counter.setAccountId(scheduled ? acSolo : acCredit);
            counter.setValue(MyMoneyMoney(amount));
            counter.setShares(counter.value());
            if (amount != 20)
                (scheduled ? counter : bank).setTagIdList({amount == 38 ? summerHolidays.id() : school.id()});
            transaction.addSplit(bank);
            transaction.addSplit(counter);
            if (scheduled) {
                MyMoneySchedule schedule(QString::number(amount), eMyMoney::Schedule::Type::Bill,
                                         eMyMoney::Schedule::Occurrence::Once, 1, eMyMoney::Schedule::PaymentType::Other,
                                         date, QDate(), true, false);
                schedule.setTransaction(transaction);
                file->addSchedule(schedule);
            } else {
                file->addTransaction(transaction);
            }
        }
        ft.commit();
    }

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(date, date);
    filter.addAccount(acChecking);
    filter.addPayee(payee);
    filter.setIncludingSchedules(scheduled);
    filter.setIncludingTransfers(!scheduled);
    if (scheduled)
        filter.addCategory(acSolo);
    if (tagSelection == 1)
        filter.addTag(summerHolidays.id());
    if (tagSelection == 2)
        filter.addTag(QString());
    XMLandback(filter);
    PivotTable table(filter);
    QCOMPARE(table.m_grid.m_total[eActual].m_total, MyMoneyMoney(-expected));
}

void PivotTableTest::testColumnType()
{
    // test column type values of other than 'month'

    TransactionHelper t1q1(QDate(2004, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2q1(QDate(2004, 2, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3q1(QDate(2004, 3, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

    TransactionHelper t1q2(QDate(2004, 4, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2q2(QDate(2004, 5, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3q2(QDate(2004, 6, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

    TransactionHelper t1y2(QDate(2005, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2y2(QDate(2005, 5, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3y2(QDate(2005, 9, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setDateFilter(QDate(2003, 12, 31), QDate(2005, 12, 31));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setColumnType(eMyMoney::Report::ColumnType::BiMonths);
    XMLandback(filter);
    PivotTable spending_b(filter);

    QVERIFY(spending_b.m_grid.m_total[eActual][0] == moZero);
    QVERIFY(spending_b.m_grid.m_total[eActual][1] == -moParent1 - moSolo);
    QVERIFY(spending_b.m_grid.m_total[eActual][2] == -moParent2 - moSolo);
    QVERIFY(spending_b.m_grid.m_total[eActual][3] == -moParent);
    QVERIFY(spending_b.m_grid.m_total[eActual][4] == moZero);
    QVERIFY(spending_b.m_grid.m_total[eActual][5] == moZero);
    QVERIFY(spending_b.m_grid.m_total[eActual][6] == moZero);
    QVERIFY(spending_b.m_grid.m_total[eActual][7] == -moSolo);
    QVERIFY(spending_b.m_grid.m_total[eActual][8] == moZero);
    QVERIFY(spending_b.m_grid.m_total[eActual][9] == -moParent1);
    QVERIFY(spending_b.m_grid.m_total[eActual][10] == moZero);
    QVERIFY(spending_b.m_grid.m_total[eActual][11] == -moParent2);
    QVERIFY(spending_b.m_grid.m_total[eActual][12] == moZero);

    filter.setColumnType(eMyMoney::Report::ColumnType::Quarters);
    XMLandback(filter);
    PivotTable spending_q(filter);

    QVERIFY(spending_q.m_grid.m_total[eActual][0] == moZero);
    QVERIFY(spending_q.m_grid.m_total[eActual][1] == -moSolo - moParent);
    QVERIFY(spending_q.m_grid.m_total[eActual][2] == -moSolo - moParent);
    QVERIFY(spending_q.m_grid.m_total[eActual][3] == moZero);
    QVERIFY(spending_q.m_grid.m_total[eActual][4] == moZero);
    QVERIFY(spending_q.m_grid.m_total[eActual][5] == -moSolo);
    QVERIFY(spending_q.m_grid.m_total[eActual][6] == -moParent1);
    QVERIFY(spending_q.m_grid.m_total[eActual][7] == -moParent2);
    QVERIFY(spending_q.m_grid.m_total[eActual][8] == moZero);

    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setName("Net Worth by Quarter");
    XMLandback(filter);
    PivotTable networth_q(filter);
    writeTable(networth_q, filter.name());

    QVERIFY(networth_q.m_grid.m_total[eActual][1] == moZero);
    QVERIFY(networth_q.m_grid.m_total[eActual][2] == -moSolo - moParent);
    QVERIFY(networth_q.m_grid.m_total[eActual][3] == -moSolo - moParent - moSolo - moParent + moCheckingOpen);
    QVERIFY(networth_q.m_grid.m_total[eActual][4] == -moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);
    QVERIFY(networth_q.m_grid.m_total[eActual][5] == -moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);
    QVERIFY(networth_q.m_grid.m_total[eActual][6] == -moSolo - moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);
    QVERIFY(networth_q.m_grid.m_total[eActual][7] == -moParent1 - moSolo - moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);
    QVERIFY(networth_q.m_grid.m_total[eActual][8] == -moParent2 - moParent1 - moSolo - moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);
    QVERIFY(networth_q.m_grid.m_total[eActual][9] == -moParent2 - moParent1 - moSolo - moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);

    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setColumnType(eMyMoney::Report::ColumnType::Years);
    XMLandback(filter);
    PivotTable spending_y(filter);

    QVERIFY(spending_y.m_grid.m_total[eActual][0] == moZero);
    QVERIFY(spending_y.m_grid.m_total[eActual][1] == -moSolo - moParent - moSolo - moParent);
    QVERIFY(spending_y.m_grid.m_total[eActual][2] == -moSolo - moParent);
    QVERIFY(spending_y.m_grid.m_total[eActual].m_total == -moSolo - moParent - moSolo - moParent - moSolo - moParent);

    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    XMLandback(filter);
    PivotTable networth_y(filter);

    QVERIFY(networth_y.m_grid.m_total[eActual][1] == moZero);
    QVERIFY(networth_y.m_grid.m_total[eActual][2] == -moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);
    QVERIFY(networth_y.m_grid.m_total[eActual][3] == -moSolo - moParent - moSolo - moParent - moSolo - moParent + moCheckingOpen + moCreditOpen);

    // Test days-based reports

    TransactionHelper t1d1(QDate(2004, 7, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2d1(QDate(2004, 7, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3d1(QDate(2004, 7, 4), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

    TransactionHelper t1d2(QDate(2004, 7, 14), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2d2(QDate(2004, 7, 15), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3d2(QDate(2004, 7, 20), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

    TransactionHelper t1d3(QDate(2004, 8, 2), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moSolo, acChecking, acSolo);
    TransactionHelper t2d3(QDate(2004, 8, 3), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent1, acCredit, acParent);
    TransactionHelper t3d3(QDate(2004, 8, 4), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), moParent2, acCredit, acParent);

    filter.setDateFilter(QDate(2004, 7, 2), QDate(2004, 7, 14));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setColumnType(eMyMoney::Report::ColumnType::Months);
    filter.setColumnsAreDays(true);
    filter.setName("Spending by Days");
    XMLandback(filter);
    PivotTable spending_days(filter);
    writeTable(spending_days, filter.name());

    QVERIFY(spending_days.m_grid.m_total[eActual][2] == -moParent2);
    QVERIFY(spending_days.m_grid.m_total[eActual][12] == -moSolo);
    QVERIFY(spending_days.m_grid.m_total[eActual].m_total == -moSolo - moParent2);

    // set the first day of the week to 1
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));

    filter.setDateFilter(QDate(2004, 7, 2), QDate(2004, 8, 1));
    filter.setRowType(eMyMoney::Report::RowType::ExpenseIncome);
    filter.setColumnType(static_cast<eMyMoney::Report::ColumnType>(7));
    filter.setColumnsAreDays(true);
    filter.setName("Spending by Weeks");
    XMLandback(filter);
    PivotTable spending_weeks(filter);
    writeTable(spending_weeks, filter.name());

    // restore the locale
    QLocale::setDefault(QLocale::system());

    QVERIFY(spending_weeks.m_grid.m_total[eActual][0] == -moParent2);
    QVERIFY(spending_weeks.m_grid.m_total[eActual][1] == moZero);
    QVERIFY(spending_weeks.m_grid.m_total[eActual][2] == -moSolo - moParent1);
    QVERIFY(spending_weeks.m_grid.m_total[eActual][3] == -moParent2);
    QVERIFY(spending_weeks.m_grid.m_total[eActual][4] == moZero);
    QVERIFY(spending_weeks.m_grid.m_total[eActual].m_total == -moSolo - moParent - moParent2);
}

void PivotTableTest::testInvestment()
{
    try {
        // Equities
        eqStock1 = makeEquity("Stock1", "STK1");
        eqStock2 = makeEquity("Stock2", "STK2");

        // Accounts
        acInvestment = makeAccount("Investment", eMyMoney::Account::Type::Investment, moZero, QDate(2004, 1, 1), acAsset);
        acStock1 = makeAccount("Stock 1", eMyMoney::Account::Type::Stock, moZero, QDate(2004, 1, 1), acInvestment, eqStock1);
        acStock2 = makeAccount("Stock 2", eMyMoney::Account::Type::Stock, moZero, QDate(2004, 1, 1), acInvestment, eqStock2);
        acDividends = makeAccount("Dividends", eMyMoney::Account::Type::Income, moZero, QDate(2004, 1, 1), acIncome);

        // Transactions
        //                         Date             Action                                              Shares                 Price   Stock     Asset Income
        InvTransactionHelper s1b1(QDate(2004, 2, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                  MyMoneyMoney(1000.00),
                                  MyMoneyMoney(100.00),
                                  acStock1,
                                  acChecking,
                                  QString());
        InvTransactionHelper s1b2(QDate(2004, 3, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                  MyMoneyMoney(1000.00),
                                  MyMoneyMoney(110.00),
                                  acStock1,
                                  acChecking,
                                  QString());
        InvTransactionHelper s1s1(QDate(2004, 4, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                  MyMoneyMoney(-200.00),
                                  MyMoneyMoney(120.00),
                                  acStock1,
                                  acChecking,
                                  QString());
        InvTransactionHelper s1s2(QDate(2004, 5, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                  MyMoneyMoney(-200.00),
                                  MyMoneyMoney(100.00),
                                  acStock1,
                                  acChecking,
                                  QString());
        InvTransactionHelper s1r1(QDate(2004, 6, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::ReinvestDividend),
                                  MyMoneyMoney(50.00),
                                  MyMoneyMoney(100.00),
                                  acStock1,
                                  QString(),
                                  acDividends);
        InvTransactionHelper s1r2(QDate(2004, 7, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::ReinvestDividend),
                                  MyMoneyMoney(50.00),
                                  MyMoneyMoney(80.00),
                                  acStock1,
                                  QString(),
                                  acDividends);
        InvTransactionHelper s1c1(QDate(2004, 8, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::Dividend),
                                  MyMoneyMoney(10.00),
                                  MyMoneyMoney(100.00),
                                  acStock1,
                                  acChecking,
                                  acDividends);
        InvTransactionHelper s1c2(QDate(2004, 9, 1),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::Dividend),
                                  MyMoneyMoney(10.00),
                                  MyMoneyMoney(120.00),
                                  acStock1,
                                  acChecking,
                                  acDividends);

        makeEquityPrice(eqStock1, QDate(2004, 10, 1), MyMoneyMoney(100.00));

        //
        // Net Worth Report (with investments)
        //

        MyMoneyReport networth_r(QLatin1String("fake-id"));
        networth_r.setRowType(eMyMoney::Report::RowType::AssetLiability);
        networth_r.setDateFilter(QDate(2004, 1, 1), QDate(2004, 12, 31).addDays(-1));
        networth_r.setName("Networth with investment");
        XMLandback(networth_r);
        PivotTable networth(networth_r);
        writeTable(networth, networth_r.name());

        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][1] == moZero);
        // 1000 shares @ $100.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][2] == MyMoneyMoney(100000.0));
        // 2000 shares @ $110.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][3] == MyMoneyMoney(220000.0));
        // 1800 shares @ $120.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][4] == MyMoneyMoney(216000.0));
        // 1600 shares @ $100.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][5] == MyMoneyMoney(160000.0));
        // 1650 shares @ $100.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][6] == MyMoneyMoney(165000.0));
        // 1700 shares @ $ 80.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][7] == MyMoneyMoney(136000.0));
        // 1700 shares @ $100.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][8] == MyMoneyMoney(170000.0));
        // 1700 shares @ $120.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][9] == MyMoneyMoney(204000.0));
        // 1700 shares @ $100.00
        QVERIFY(networth.m_grid["Asset"]["Investment"].m_total[eActual][10] == MyMoneyMoney(170000.0));

    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

void PivotTableTest::testBudget()
{
    // 1. Budget on A, transactions on A
    {
        BudgetHelper budget;
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acSolo, false, MyMoneyMoney(100.0));

        MyMoneyReport report(eMyMoney::Report::RowType::BudgetActual,
                             static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                             eMyMoney::TransactionFilter::Date::YearToDate,
                             eMyMoney::Report::DetailLevel::Top,
                             eMyMoney::Report::Origin::BuiltIn,
                             "Yearly Budgeted vs. Actual",
                             "Default Report");
        PivotTable table(report);
    }

    // 2. Budget on B, not applying to sub accounts, transactions on B and B:1
    {
        BudgetHelper budget;
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acParent, false, MyMoneyMoney(100.0));
        MyMoneyReport report(eMyMoney::Report::RowType::BudgetActual,
                             static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                             eMyMoney::TransactionFilter::Date::YearToDate,
                             eMyMoney::Report::DetailLevel::Top,
                             eMyMoney::Report::Origin::BuiltIn,
                             "Yearly Budgeted vs. Actual",
                             "Default Report");
        PivotTable table(report);
    }

    //  - Both B and B:1 totals should show up
    //  - B actuals compare against B budget
    //  - B:1 actuals compare against 0

    // 3. Budget on C, applying to sub accounts, transactions on C and C:1 and C:1:a
    {
        BudgetHelper budget;
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acParent, true, MyMoneyMoney(100.0));
        MyMoneyReport report(eMyMoney::Report::RowType::BudgetActual,
                             static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                             eMyMoney::TransactionFilter::Date::YearToDate,
                             eMyMoney::Report::DetailLevel::Top,
                             eMyMoney::Report::Origin::BuiltIn,
                             "Yearly Budgeted vs. Actual",
                             "Default Report");
        PivotTable table(report);
    }

    //  - Only C totals show up, not C:1 or C:1:a totals
    //  - C + C:1 totals compare against C budget

    // 4. Budget on D, not applying to sub accounts, budget on D:1 not applying, budget on D:2 applying.  Transactions on D, D:1, D:2, D:2:a, D:2:b
    {
        BudgetHelper budget;
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acParent, false, MyMoneyMoney(100.0));
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acChild, false, MyMoneyMoney(100.0));
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acSecondChild, true, MyMoneyMoney(100.0));
        MyMoneyReport report(eMyMoney::Report::RowType::BudgetActual,
                             static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                             eMyMoney::TransactionFilter::Date::YearToDate,
                             eMyMoney::Report::DetailLevel::Top,
                             eMyMoney::Report::Origin::BuiltIn,
                             "Yearly Budgeted vs. Actual",
                             "Default Report");
        PivotTable table(report);
    }

    //  - Totals for D, D:1, D:2 show up.  D:2:a and D:2:b do not
    //  - D actuals (only) compare against D budget
    //  - Ditto for D:1
    //  - D:2 actuals and children compare against D:2 budget

    // 5. Budget on E, no transactions on E
    {
        BudgetHelper budget;
        budget += BudgetEntryHelper(QDate(2006, 1, 1), acSolo, false, MyMoneyMoney(100.0));
        MyMoneyReport report(eMyMoney::Report::RowType::BudgetActual,
                             static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                             eMyMoney::TransactionFilter::Date::YearToDate,
                             eMyMoney::Report::DetailLevel::Top,
                             eMyMoney::Report::Origin::BuiltIn,
                             "Yearly Budgeted vs. Actual",
                             "Default Report");
        PivotTable table(report);
    }
}

void PivotTableTest::testHtmlEncoding()
{
    MyMoneyReport filter(QLatin1String("fake-id"));
    filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
    filter.setDateFilter(QDate(2004, 1, 1), QDate(2005, 1, 1).addDays(-1));
    XMLandback(filter);
    PivotTable networth_f(filter);

    const auto encoding = KMM_Codec::encodingForLocale();
    QString html = networth_f.renderReport(QLatin1String("html"), encoding, filter.name());

    static const QRegularExpression rx(QLatin1String("^.*<meta .* charset=" + encoding + ".*>.*"),
                                       QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    QVERIFY(rx.match(html).hasMatch());
}

void PivotTableTest::testCurrentDateColumnUsesEvaluationDate()
{
    MyMoneyReport report;

    // Report range
    report.setDateFilter(QDate(2025, 8, 29), QDate(2026, 2, 28));

    // Mixed-time settings
    report.setEvaluationDate(QDate(2025, 11, 29));
    report.setColumnType(eMyMoney::Report::ColumnType::Days);

    PivotTable pivot(report);

    pivot.calculateColumnHeadings();

    const int splitColumn = pivot.currentDateColumn();
    QVERIFY(splitColumn >= 0);

    const QDate splitDate = pivot.columnDate(splitColumn);

    QCOMPARE(splitDate, QDate(2025, 11, 29));
}

void PivotTableTest::testCurrentDateColumnUsesEvaluationDateMonthly()
{
    MyMoneyReport report;

    report.setDateFilter(QDate(2025, 8, 1), QDate(2026, 2, 28));
    report.setEvaluationDate(QDate(2025, 11, 29));
    report.setColumnType(eMyMoney::Report::ColumnType::Months);

    PivotTable pivot(report);
    pivot.calculateColumnHeadings();

    const int splitColumn = pivot.currentDateColumn();
    QVERIFY(splitColumn >= 0);

    const QDate splitBoundary = pivot.columnDate(splitColumn);
    const QDate evalDate = report.evaluationDate();

    // Evaluation date must fall before the boundary
    QVERIFY(evalDate < splitBoundary);

    // And after the previous boundary (if it exists)
    if (splitColumn > 0) {
        const QDate prevBoundary = pivot.columnDate(splitColumn - 1);
        QVERIFY(evalDate >= prevBoundary);
    }
}

namespace {
/**
 * The opening balance of a report is taken from the journal, the reference
 * for it is the balance MyMoneyFile reports for the day before the report starts.
 */
MyMoneyMoney balanceBeforeStart(const QString& accountId, const QDate& reportStart)
{
    return MyMoneyFile::instance()->balance(accountId, reportStart.addDays(-1));
}

/**
 * Adds a stock split of @a stockAccountId. InvTransactionHelper does not set the action that
 * marks the transaction as a stock split, so the transaction is created here.
 */
void addStockSplit(const QDate& date, const QString& stockAccountId, const MyMoneyMoney& factor)
{
    MyMoneyTransaction t;
    t.setPostDate(date);
    t.setCommodity("USD");
    MyMoneySplit split;
    split.setAccountId(stockAccountId);
    split.setShares(factor);
    split.setValue(MyMoneyMoney());
    split.setAction(MyMoneySplit::actionName(eMyMoney::Split::Action::SplitShares));
    t.addSplit(split);

    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addTransaction(t);
    ft.commit();
}

void closeAccount(const QString& accountId)
{
    MyMoneyFileTransaction ft;
    auto account = MyMoneyFile::instance()->account(accountId);
    account.setClosed(true);
    MyMoneyFile::instance()->modifyAccount(account);
    ft.commit();
}
} // namespace

void PivotTableTest::testOpeningBalanceWithEarlierTransactions()
{
    // The opening balance of a net worth report has to be the balance
    // of the day before the report starts, for assets and for liabilities.
    try {
        const auto acBasic = makeAccount("Basic Account", eMyMoney::Account::Type::Checkings, MyMoneyMoney(1200000), QDate(2003, 1, 1), acAsset);
        const auto acSavings = makeAccount("Savings Account", eMyMoney::Account::Type::Savings, MyMoneyMoney(500000), QDate(2003, 6, 1), acAsset);
        const auto acCard = makeAccount("Basic Card", eMyMoney::Account::Type::CreditCard, MyMoneyMoney(-70000), QDate(2003, 1, 1), acLiability);
        const auto ctIncome = makeAccount("Basic Income", eMyMoney::Account::Type::Income, MyMoneyMoney(), QDate(2003, 1, 1), acIncome);
        const auto ctExpense = makeAccount("Basic Expense", eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2003, 1, 1), acExpense);

        TransactionHelper t1(QDate(2003, 8, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-300000), acBasic, ctIncome);
        TransactionHelper t2(QDate(2004, 2, 10), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), MyMoneyMoney(45000), acBasic, ctExpense);
        TransactionHelper t3(QDate(2004, 5, 20), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), MyMoneyMoney(12000), acCard, ctExpense);
        TransactionHelper t4(QDate(2004, 9, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Transfer), MyMoneyMoney(100000), acBasic, acSavings);
        // inside the report period, must not be part of the opening balance
        TransactionHelper t5(QDate(2005, 2, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-77000), acBasic, ctIncome);

        const QDate start(2005, 1, 1);
        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(start, QDate(2005, 3, 31));
        filter.setName("Opening balance with earlier transactions");
        XMLandback(filter);
        PivotTable networth(filter);
        writeTable(networth, filter.name());

        const auto basic = balanceBeforeStart(acBasic, start);
        const auto savings = balanceBeforeStart(acSavings, start);
        const auto card = balanceBeforeStart(acCard, start);
        // the references themselves must not be trivial
        QVERIFY(!basic.isZero());
        QVERIFY(!savings.isZero());
        QVERIFY(!card.isZero());

        QCOMPARE(networth.m_grid["Asset"]["Basic Account"][ReportAccount(acBasic)][eActual][0].toDouble(), basic.toDouble());
        QCOMPARE(networth.m_grid["Asset"]["Savings Account"][ReportAccount(acSavings)][eActual][0].toDouble(), savings.toDouble());
        QCOMPARE(networth.m_grid["Liability"]["Basic Card"][ReportAccount(acCard)][eActual][0].toDouble(), (-card).toDouble());

        // the columns after the opening balance include the transaction inside the period
        QCOMPARE(networth.m_grid["Asset"]["Basic Account"][ReportAccount(acBasic)][eActual][1].toDouble(),
                 MyMoneyFile::instance()->balance(acBasic, QDate(2005, 1, 31)).toDouble());
        QCOMPARE(networth.m_grid["Asset"]["Basic Account"][ReportAccount(acBasic)][eActual][2].toDouble(),
                 MyMoneyFile::instance()->balance(acBasic, QDate(2005, 2, 28)).toDouble());
    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

void PivotTableTest::testOpeningBalanceOfClosedAccounts()
{
    // An account can only be closed when its balance is zero, so a closed account
    // that had a balance during the report period was emptied inside or after it.
    // Such an account is part of the report: when it has activity in the report
    // period, or when it had a balance at the start. Its opening balance is the
    // balance of the day before the start. A closed account that had no balance
    // at the start and has no activity in the report period is not shown.
    try {
        const auto acActive = makeAccount("Closed with activity", eMyMoney::Account::Type::Checkings, MyMoneyMoney(500000), QDate(2003, 1, 1), acAsset);
        const auto acEmptiedAfter =
            makeAccount("Closed after the period", eMyMoney::Account::Type::Checkings, MyMoneyMoney(300000), QDate(2003, 1, 1), acAsset);
        const auto acEmptiedBefore =
            makeAccount("Closed before the period", eMyMoney::Account::Type::Checkings, MyMoneyMoney(100000), QDate(2003, 1, 1), acAsset);
        const auto acOpen = makeAccount("Open without activity", eMyMoney::Account::Type::Checkings, MyMoneyMoney(200000), QDate(2003, 1, 1), acAsset);
        const auto ctIncome = makeAccount("Basic Income", eMyMoney::Account::Type::Income, MyMoneyMoney(), QDate(2003, 1, 1), acIncome);
        const auto ctExpense = makeAccount("Basic Expense", eMyMoney::Account::Type::Expense, MyMoneyMoney(), QDate(2003, 1, 1), acExpense);

        TransactionHelper t1(QDate(2004, 5, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-40000), acActive, ctIncome);
        TransactionHelper t2(QDate(2004, 6, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-30000), acEmptiedAfter, ctIncome);
        TransactionHelper t3(QDate(2004, 8, 1),
                             MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                             MyMoneyMoney(100000),
                             acEmptiedBefore,
                             ctExpense);
        // emptied inside the report period
        TransactionHelper t4(QDate(2005, 2, 10), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), MyMoneyMoney(540000), acActive, ctExpense);
        // The first journal entry after the report period is counted as activity of the
        // report period, so another account has the first one.
        const auto acOther = makeAccount("Other Account", eMyMoney::Account::Type::Checkings, MyMoneyMoney(), QDate(2003, 1, 1), acAsset);
        TransactionHelper t5(QDate(2005, 4, 15), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-1000), acOther, ctIncome);
        // emptied after the report period
        TransactionHelper t6(QDate(2006, 3, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal), MyMoneyMoney(330000), acEmptiedAfter, ctExpense);

        closeAccount(acActive);
        closeAccount(acEmptiedAfter);
        closeAccount(acEmptiedBefore);

        const QDate start(2005, 1, 1);
        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(start, QDate(2005, 3, 31));
        filter.setName("Opening balance of closed accounts");
        XMLandback(filter);
        PivotTable networth(filter);
        writeTable(networth, filter.name());

        // activity in the report period
        QVERIFY(networth.m_grid["Asset"].contains("Closed with activity"));
        QCOMPARE(networth.m_grid["Asset"]["Closed with activity"][ReportAccount(acActive)][eActual][0].toDouble(),
                 balanceBeforeStart(acActive, start).toDouble());
        QCOMPARE(networth.m_grid["Asset"]["Closed with activity"][ReportAccount(acActive)][eActual][0].toDouble(), MyMoneyMoney(540000).toDouble());

        // no activity, but it had a balance during the whole report period
        QVERIFY(networth.m_grid["Asset"].contains("Closed after the period"));
        QCOMPARE(networth.m_grid["Asset"]["Closed after the period"][ReportAccount(acEmptiedAfter)][eActual][0].toDouble(),
                 balanceBeforeStart(acEmptiedAfter, start).toDouble());
        QCOMPARE(networth.m_grid["Asset"]["Closed after the period"][ReportAccount(acEmptiedAfter)][eActual][0].toDouble(), MyMoneyMoney(330000).toDouble());
        QCOMPARE(networth.m_grid["Asset"]["Closed after the period"][ReportAccount(acEmptiedAfter)][eActual][3].toDouble(), MyMoneyMoney(330000).toDouble());

        QVERIFY(networth.m_grid["Asset"].contains("Open without activity"));
        QCOMPARE(networth.m_grid["Asset"]["Open without activity"][ReportAccount(acOpen)][eActual][0].toDouble(), balanceBeforeStart(acOpen, start).toDouble());

        // no activity and nothing left at the start of the report period
        QVERIFY(!networth.m_grid["Asset"].contains("Closed before the period"));
    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

void PivotTableTest::testOpeningBalanceWithStockSplitBeforeStart()
{
    // The shares of an investment are multiplied by the factor of a stock split
    // that happened before the report starts, but not by one on the start date.
    try {
        eqStock1 = makeEquity("Stock1", "STK1");
        acInvestment = makeAccount("Investment", eMyMoney::Account::Type::Investment, MyMoneyMoney(), QDate(2003, 1, 1), acAsset);
        acStock1 = makeAccount("Stock 1", eMyMoney::Account::Type::Stock, MyMoneyMoney(), QDate(2003, 1, 1), acInvestment, eqStock1);

        // 100.001 shares, a reverse split of 3:1 makes 33.33366... which is rounded by the security
        InvTransactionHelper b1(QDate(2004, 2, 1),
                                MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                MyMoneyMoney(100.001),
                                MyMoneyMoney(1000.00),
                                acStock1,
                                acChecking,
                                QString());
        addStockSplit(QDate(2004, 6, 1), acStock1, MyMoneyMoney(1, 3));
        InvTransactionHelper b2(QDate(2004, 9, 1),
                                MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                MyMoneyMoney(10.00),
                                MyMoneyMoney(1000.00),
                                acStock1,
                                acChecking,
                                QString());
        // on the start date
        addStockSplit(QDate(2005, 1, 1), acStock1, MyMoneyMoney(2));

        const QDate start(2005, 1, 1);
        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(start, QDate(2005, 3, 31));
        filter.setName("Opening balance with stock split");
        XMLandback(filter);
        PivotTable networth(filter);
        writeTable(networth, filter.name());

        // all prices are 1000.00 so the value is the number of shares times 1000
        const auto shares = balanceBeforeStart(acStock1, start);
        QVERIFY(!shares.isZero());
        QCOMPARE(networth.m_grid["Asset"]["Investment"].m_total[eActual][0].toDouble(), (shares * MyMoneyMoney(1000)).toDouble());
    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

void PivotTableTest::testOpeningBalanceWithStockSplitAfterStart()
{
    // A stock split after the report starts does not change the opening balance: it is the number of shares that were
    // bought before the start. MyMoneyFile::balance() gets the same number only if the start is in the first half of the
    // journal. In the second half it works backwards from the total and undoes the split with a division that was
    // rounded by the security, 100 shares and a split by 1:7 give 100.002 shares. The report does not use that.
    try {
        eqStock1 = makeEquity("Stock1", "STK1");
        acInvestment = makeAccount("Investment", eMyMoney::Account::Type::Investment, MyMoneyMoney(), QDate(2003, 1, 1), acAsset);
        acStock1 = makeAccount("Stock 1", eMyMoney::Account::Type::Stock, MyMoneyMoney(), QDate(2003, 1, 1), acInvestment, eqStock1);
        const auto acBasic = makeAccount("Basic Account", eMyMoney::Account::Type::Checkings, MyMoneyMoney(1000000), QDate(2003, 1, 1), acAsset);
        const auto ctIncome = makeAccount("Basic Income", eMyMoney::Account::Type::Income, MyMoneyMoney(), QDate(2003, 1, 1), acIncome);

        // 100 shares, a split by 1:7 makes 14.285714... shares which the security rounds to 14.286
        InvTransactionHelper b1(QDate(2004, 2, 1),
                                MyMoneySplit::actionName(eMyMoney::Split::Action::BuyShares),
                                MyMoneyMoney(100),
                                MyMoneyMoney(1000.00),
                                acStock1,
                                acChecking,
                                QString());
        for (int day = 1; day <= 20; ++day) {
            TransactionHelper deposit(QDate(2004, 3, day), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-1000), acBasic, ctIncome);
        }
        addStockSplit(QDate(2005, 2, 1), acStock1, MyMoneyMoney(1, 7));

        const QDate start(2005, 1, 1);
        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(start, QDate(2005, 3, 31));
        filter.setName("Opening balance with stock split after the start");
        XMLandback(filter);
        PivotTable networth(filter);
        writeTable(networth, filter.name());

        // all prices are 1000.00 so the value is the number of shares times 1000
        QCOMPARE(networth.m_grid["Asset"]["Investment"].m_total[eActual][0].toDouble(), MyMoneyMoney(100 * 1000).toDouble());
    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

void PivotTableTest::testOpeningBalanceAroundStartDate()
{
    // A transaction on the day before the report starts is part of the opening
    // balance, one on the start date is not.
    try {
        const auto acBasic = makeAccount("Basic Account", eMyMoney::Account::Type::Checkings, MyMoneyMoney(1000000), QDate(2003, 1, 1), acAsset);
        const auto ctIncome = makeAccount("Basic Income", eMyMoney::Account::Type::Income, MyMoneyMoney(), QDate(2003, 1, 1), acIncome);

        TransactionHelper t1(QDate(2004, 12, 30), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-10000), acBasic, ctIncome);
        TransactionHelper t2(QDate(2004, 12, 31), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-20000), acBasic, ctIncome);
        TransactionHelper t3(QDate(2005, 1, 1), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-40000), acBasic, ctIncome);
        TransactionHelper t4(QDate(2005, 1, 2), MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit), MyMoneyMoney(-80000), acBasic, ctIncome);

        const QDate start(2005, 1, 1);
        MyMoneyReport filter(QLatin1String("fake-id"));
        filter.setRowType(eMyMoney::Report::RowType::AssetLiability);
        filter.setDateFilter(start, QDate(2005, 3, 31));
        filter.setName("Opening balance around the start date");
        XMLandback(filter);
        PivotTable networth(filter);
        writeTable(networth, filter.name());

        const auto& row = networth.m_grid["Asset"]["Basic Account"][ReportAccount(acBasic)][eActual];
        QCOMPARE(row[0].toDouble(), MyMoneyMoney(1030000).toDouble());
        QCOMPARE(row[0].toDouble(), balanceBeforeStart(acBasic, start).toDouble());
        // the first column is the end of January
        QCOMPARE(row[1].toDouble(), MyMoneyMoney(1150000).toDouble());
    } catch (const MyMoneyException& e) {
        QFAIL(e.what());
    }
}

// Exercise the report configurations consumed by the dashboard data requests.
// These tests cover the native grid contract, not the dashboard UI or its cache.
void PivotTableTest::testDashboardNetWorthColumns()
{
    const QDate today(2005, 1, 15);
    const QDate firstMonth(today.year(), today.month(), 1);
    const auto withdrawal = moCheckingOpen.abs() + moCreditOpen.abs() + MyMoneyMoney(100);
    TransactionHelper transaction(QDate(2005, 1, 10),
                                  MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal),
                                  withdrawal, acChecking, acSolo);

    auto config = [](const QDate& from, const QDate& to, bool daily) {
        MyMoneyReport report(eMyMoney::Report::RowType::AssetLiability,
                             static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                             eMyMoney::TransactionFilter::Date::UserDefined,
                             eMyMoney::Report::DetailLevel::Total,
                             eMyMoney::Report::Origin::Generated,
                             QStringLiteral("Dashboard net worth"), QStringLiteral("Test"));
        report.setDateFilter(from, to);
        report.setColumnsAreDays(daily);
        report.setConvertCurrency(true);
        report.setIncludingSchedules(false);
        report.setIncludingForecast(false);
        return report;
    };
    PivotTable history(config(firstMonth.addYears(-10), firstMonth.addDays(-1), false));
    QCOMPARE(history.columnCount(), 121);
    const auto historicalTotals = history.grid().m_total.value(eActual);
    QVERIFY(historicalTotals.size() >= history.columnCount());
    QVERIFY(MyMoneyMoney(historicalTotals.at(120)) == moCheckingOpen + moCreditOpen);

    PivotTable current(config(today, today, true));
    QCOMPARE(current.columnCount(), 2);
    const auto grid = current.grid();
    const auto totals = grid.m_total.value(eActual);
    QVERIFY(totals.size() >= current.columnCount());
    const MyMoneyMoney expected = moCheckingOpen + moCreditOpen - withdrawal;
    QVERIFY(expected.isNegative());
    QVERIFY(MyMoneyMoney(totals.at(1)) == expected);

    MyMoneyMoney sum;
    for (auto group = grid.cbegin(); group != grid.cend(); ++group) {
        for (auto inner = group.value().cbegin(); inner != group.value().cend(); ++inner) {
            for (auto account = inner.value().cbegin(); account != inner.value().cend(); ++account) {
                const auto cells = account.value().value(eActual);
                QVERIFY(cells.size() >= current.columnCount());
                MyMoneyMoney value(cells.at(1));
                if (group.value().m_inverted)
                    value = -value;
                sum += value;
            }
        }
    }
    QVERIFY(sum == expected);
}

void PivotTableTest::testDashboardIncomeExpenseReversals()
{
    const auto income = makeAccount(QStringLiteral("Dashboard income"), eMyMoney::Account::Type::Income,
                                    MyMoneyMoney(), QDate(2004, 1, 1), acIncome);
    const auto expenseAction = MyMoneySplit::actionName(eMyMoney::Split::Action::Withdrawal);
    const auto incomeAction = MyMoneySplit::actionName(eMyMoney::Split::Action::Deposit);
    TransactionHelper expense(QDate(2004, 10, 1), expenseAction, MyMoneyMoney(100), acChecking, acSolo);
    TransactionHelper refund(QDate(2004, 11, 1), expenseAction, MyMoneyMoney(-150), acChecking, acSolo);
    TransactionHelper payment(QDate(2004, 10, 2), incomeAction, MyMoneyMoney(-200), acChecking, income);
    TransactionHelper reversal(QDate(2004, 11, 2), incomeAction, MyMoneyMoney(250), acChecking, income);

    MyMoneyReport report(eMyMoney::Report::RowType::ExpenseIncome,
                         static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                         eMyMoney::TransactionFilter::Date::UserDefined,
                         eMyMoney::Report::DetailLevel::All,
                         eMyMoney::Report::Origin::Generated,
                         QStringLiteral("Dashboard income and expenses"), QStringLiteral("Test"));
    report.setDateFilter(QDate(2004, 1, 1), QDate(2004, 11, 15));
    report.setColumnsAreDays(false);
    report.setConvertCurrency(true);
    report.setIncludingSchedules(false);
    report.setIncludingForecast(false);
    report.setIncludingTransfers(false);
    PivotTable table(report);
    QCOMPARE(table.columnCount(), 11);
    const auto grid = table.grid();
    for (const auto type : {eMyMoney::Account::Type::Income, eMyMoney::Account::Type::Expense}) {
        const auto key = MyMoneyAccount::accountTypeToString(type);
        QVERIFY(grid.contains(key));
        const auto group = grid.value(key);
        const auto totals = group.m_total.value(eActual);
        QVERIFY(totals.size() >= table.columnCount());
        const auto expectedMonth = type == eMyMoney::Account::Type::Income ? MyMoneyMoney(-250) : MyMoneyMoney(-150);
        QVERIFY(MyMoneyMoney(totals.at(10)) == expectedMonth);
        MyMoneyMoney year;
        for (int column = 0; column < table.columnCount(); ++column)
            year += totals.at(column);
        QVERIFY(year == MyMoneyMoney(-50));
    }
}
