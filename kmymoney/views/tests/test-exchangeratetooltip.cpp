/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test-exchangeratetooltip.h"

#include <QDate>
#include <QTest>

#include <KLocalizedString>

#include "creditdebitedit.h"
#include "exchangeratetooltip.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"

namespace {
// invented currencies and prices
const MyMoneySecurity eur(QStringLiteral("EUR"), QStringLiteral("Euro"), QString(QChar(0x20ac)), 100, 100, 4);
const MyMoneySecurity ron(QStringLiteral("RON"), QStringLiteral("Romanian Leu"), QStringLiteral("lei"), 100, 100, 4);
const QDate day(2026, 3, 10);
}

void ExchangeRateToolTipTest::initTestCase()
{
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("kmymoney"));
}

void ExchangeRateToolTipTest::init()
{
    const auto file = MyMoneyFile::instance();
    MyMoneyFileTransaction ft;
    file->addCurrency(eur);
    file->addCurrency(ron);
    file->setBaseCurrency(eur);
    file->addPrice(MyMoneyPrice(QStringLiteral("EUR"), QStringLiteral("RON"), day, MyMoneyMoney(5, 1), QStringLiteral("Test source")));
    ft.commit();
}

void ExchangeRateToolTipTest::cleanup()
{
    MyMoneyFile::instance()->unload();
}

// the transaction is in EUR and the category in RON
static void setAmounts(CreditDebitEdit& edit, const MyMoneyMoney& value, const MyMoneyMoney& shares)
{
    edit.setCommodity(eur);
    edit.setSharesCommodity(ron);
    edit.setValue(value);
    edit.setShares(shares);
}

void ExchangeRateToolTipTest::testSingleCurrency()
{
    CreditDebitEdit edit(nullptr);
    edit.setCommodity(eur);
    edit.setValue(MyMoneyMoney(10, 1));
    QVERIFY(exchangeRateToolTip(&edit, day).isEmpty());
}

void ExchangeRateToolTipTest::testNoAmount()
{
    CreditDebitEdit edit(nullptr);
    setAmounts(edit, MyMoneyMoney(), MyMoneyMoney());
    QVERIFY(exchangeRateToolTip(&edit, day).isEmpty());
}

void ExchangeRateToolTipTest::testNoPrice()
{
    CreditDebitEdit edit(nullptr);
    setAmounts(edit, MyMoneyMoney(10, 1), MyMoneyMoney(50, 1));
    // no price on or before this date
    const auto text = exchangeRateToolTip(&edit, day.addDays(-1));
    QVERIFY(text.contains(QStringLiteral("no price")));
    QVERIFY(text.contains(QStringLiteral("entered by hand")));
}

void ExchangeRateToolTipTest::testRateOfPrice()
{
    CreditDebitEdit edit(nullptr);
    setAmounts(edit, MyMoneyMoney(10, 1), MyMoneyMoney(50, 1));
    const auto text = exchangeRateToolTip(&edit, day);
    QVERIFY(text.contains(QStringLiteral("taken from the price list")));
    QVERIFY(text.contains(QStringLiteral("Test source")));
    QVERIFY(!text.contains(QStringLiteral("entered by hand")));
}

void ExchangeRateToolTipTest::testRateOfInversePrice()
{
    // only the price of RON in EUR is stored
    MyMoneyFile::instance()->unload();
    const auto file = MyMoneyFile::instance();
    MyMoneyFileTransaction ft;
    file->addCurrency(eur);
    file->addCurrency(ron);
    file->setBaseCurrency(eur);
    file->addPrice(MyMoneyPrice(QStringLiteral("RON"), QStringLiteral("EUR"), day, MyMoneyMoney(1, 5), QStringLiteral("Test source")));
    ft.commit();

    CreditDebitEdit edit(nullptr);
    setAmounts(edit, MyMoneyMoney(10, 1), MyMoneyMoney(50, 1));
    QVERIFY(exchangeRateToolTip(&edit, day).contains(QStringLiteral("taken from the price list")));
}

void ExchangeRateToolTipTest::testDifferentRate()
{
    CreditDebitEdit edit(nullptr);
    // 4.8 instead of 5
    setAmounts(edit, MyMoneyMoney(10, 1), MyMoneyMoney(48, 1));
    const auto text = exchangeRateToolTip(&edit, day);
    QVERIFY(text.contains(QStringLiteral("differs from the price list")));
    QVERIFY(text.contains(QStringLiteral("entered by hand")));
}

void ExchangeRateToolTipTest::testPriceOfEarlierDate()
{
    CreditDebitEdit edit(nullptr);
    setAmounts(edit, MyMoneyMoney(10, 1), MyMoneyMoney(50, 1));
    // the price of the day before is used for a later date
    const auto text = exchangeRateToolTip(&edit, day.addDays(20));
    QVERIFY(text.contains(QStringLiteral("taken from the price list")));
}

void ExchangeRateToolTipTest::testStoredOrigin()
{
    CreditDebitEdit edit(nullptr);
    // the amounts say 4.8 and the price list 5, but the note of the split names the price of the day
    setAmounts(edit, MyMoneyMoney(10, 1), MyMoneyMoney(48, 1));
    const auto text = exchangeRateToolTip(&edit, day.addDays(3), day, QStringLiteral("Test source"));
    QVERIFY(text.contains(QStringLiteral("taken from the price list")));
    QVERIFY(text.contains(QStringLiteral("Test source")));
    // the rate of the price is shown, not the one worked out from the rounded amounts
    QVERIFY(text.contains(QStringLiteral("5.000000")) || text.contains(QStringLiteral("5,000000")));
    QVERIFY(!text.contains(QStringLiteral("entered by hand")));

    // without a note the rate is judged by the amounts
    QVERIFY(exchangeRateToolTip(&edit, day).contains(QStringLiteral("entered by hand")));
}

QTEST_MAIN(ExchangeRateToolTipTest)
