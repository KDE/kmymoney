/*
    SPDX-FileCopyrightText: 2026 Eric Stevens <hilderic@stevensvanham.eu>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test-fixtransactionratesdlg.h"

#include <QPushButton>
#include <QTest>
#include <QTreeWidget>

#include "kfixtransactionratesdlg.h"
#include "kmymoneydateedit.h"
#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyfile.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"
#include "mymoneysplit.h"
#include "mymoneytransaction.h"

QTEST_MAIN(FixTransactionRatesDlgTest)

namespace {
const QDate day(2026, 3, 5);

// invented data: a checking account in EUR, an expense category in USD
// and a transaction of 100 EUR that was entered at the rate 1.10
void createFile(const MyMoneyMoney& enteredAmount, const QDate& rateDate = QDate())
{
    const auto file = MyMoneyFile::instance();
    MyMoneyFileTransaction ft;
    const MyMoneySecurity euro(QStringLiteral("EUR"), QStringLiteral("Euro"), QStringLiteral("EUR"), 100, 100);
    const MyMoneySecurity dollar(QStringLiteral("USD"), QStringLiteral("US Dollar"), QStringLiteral("USD"), 100, 100);
    file->addCurrency(euro);
    file->addCurrency(dollar);
    file->setBaseCurrency(euro);

    MyMoneyAccount checking;
    checking.setName(QStringLiteral("Checking"));
    checking.setAccountType(eMyMoney::Account::Type::Checkings);
    checking.setCurrencyId(QStringLiteral("EUR"));
    auto assetRoot = file->asset();
    file->addAccount(checking, assetRoot);

    MyMoneyAccount foreign;
    foreign.setName(QStringLiteral("Dollar costs"));
    foreign.setAccountType(eMyMoney::Account::Type::Expense);
    foreign.setCurrencyId(QStringLiteral("USD"));
    auto expenseRoot = file->expense();
    file->addAccount(foreign, expenseRoot);

    MyMoneyTransaction transaction;
    transaction.setPostDate(day);
    transaction.setCommodity(QStringLiteral("EUR"));
    MyMoneySplit bank;
    bank.setAccountId(checking.id());
    bank.setValue(MyMoneyMoney(-10000, 100));
    bank.setShares(MyMoneyMoney(-10000, 100));
    transaction.addSplit(bank);
    MyMoneySplit asset;
    asset.setAccountId(foreign.id());
    asset.setValue(MyMoneyMoney(10000, 100));
    asset.setShares(enteredAmount);
    if (rateDate.isValid()) {
        asset.setExchangeRateOrigin(rateDate, QStringLiteral("Test source"));
    }
    transaction.addSplit(asset);
    file->addTransaction(transaction);
    ft.commit();
}

void addPrice(const QDate& date, const MyMoneyMoney& rate)
{
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addPrice(MyMoneyPrice(QStringLiteral("EUR"), QStringLiteral("USD"), date, rate, QStringLiteral("Test source")));
    ft.commit();
}

QTreeWidget* scan(KFixTransactionRatesDlg& dlg)
{
    dlg.findChild<KMyMoneyDateEdit*>(QStringLiteral("m_from"))->setDate(QDate(2026, 1, 1));
    dlg.findChild<KMyMoneyDateEdit*>(QStringLiteral("m_to"))->setDate(QDate(2026, 12, 31));
    dlg.findChild<QPushButton*>(QStringLiteral("m_scanButton"))->click();
    return dlg.findChild<QTreeWidget*>(QStringLiteral("m_list"));
}
}

void FixTransactionRatesDlgTest::cleanup()
{
    MyMoneyFile::instance()->unload();
}

void FixTransactionRatesDlgTest::testListsUnconvertedSplit()
{
    // the amount of the split is not converted: 100 USD for 100 EUR
    createFile(MyMoneyMoney(10000, 100));
    addPrice(day, MyMoneyMoney(110, 100));

    KFixTransactionRatesDlg dlg;
    const auto list = scan(dlg);
    QVERIFY(list);
    QCOMPARE(list->topLevelItemCount(), 1);
    const auto item = list->topLevelItem(0);
    QCOMPARE(item->text(0), QStringLiteral("2026-03-05"));
    QVERIFY(item->text(1).endsWith(QStringLiteral("Dollar costs")));
    // 100 EUR at the rate 1.10
    QVERIFY(item->text(6).contains(QStringLiteral("110")));
    // the rate is shown with the precision of the currencies
    QVERIFY(item->text(8).startsWith(QStringLiteral("1.1")));
}

void FixTransactionRatesDlgTest::testRateOfALaterDay()
{
    // entered at the last known rate of 1.10, the rate of the day is published later
    createFile(MyMoneyMoney(11000, 100), day.addDays(-1));
    addPrice(day.addDays(-1), MyMoneyMoney(110, 100));

    KFixTransactionRatesDlg dlg;
    QCOMPARE(scan(dlg)->topLevelItemCount(), 0);

    addPrice(day, MyMoneyMoney(120, 100));
    const auto list = scan(dlg);
    QCOMPARE(list->topLevelItemCount(), 1);
    // 100 EUR at the rate 1.20
    QVERIFY(list->topLevelItem(0)->text(6).contains(QStringLiteral("120")));
}
