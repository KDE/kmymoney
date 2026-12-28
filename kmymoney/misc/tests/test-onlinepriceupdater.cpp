/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test-onlinepriceupdater.h"

#include <QTest>

#include "mymoneymoney.h"
#include "mymoneyprice.h"
#include "onlinepriceupdater.h"

QTEST_GUILESS_MAIN(OnlinePriceUpdaterTest)

namespace {
const QString official(QStringLiteral("Official"));
const QString online(QStringLiteral("Online"));
const QString builtIn(QStringLiteral("KMyMoney"));
const QString manual(QStringLiteral("User"));

void add(MyMoneyPriceEntries& entries, int day, const QString& source)
{
    const QDate date(2026, 3, day);
    entries.insert(date, MyMoneyPrice(QStringLiteral("EUR"), QStringLiteral("USD"), date, MyMoneyMoney::ONE, source));
}
}

void OnlinePriceUpdaterTest::testOfficialReplaces()
{
    // the official rate takes the place of one from an online source
    QVERIFY(OnlinePriceUpdater::officialReplaces(online, official, true));
    // but not of a price entered by hand or taken from a transaction
    QVERIFY(!OnlinePriceUpdater::officialReplaces(manual, official, false));
    // nor of the fixed rate of a replaced currency
    QVERIFY(!OnlinePriceUpdater::officialReplaces(builtIn, official, true));
    QVERIFY(!OnlinePriceUpdater::officialReplaces(QStringLiteral("Transaction"), official, false));
    // an official rate stays as it is, and nothing is replaced without an official source
    QVERIFY(!OnlinePriceUpdater::officialReplaces(official, official, true));
    QVERIFY(!OnlinePriceUpdater::officialReplaces(online, QString(), true));
}

void OnlinePriceUpdaterTest::testKeepsOfficial()
{
    QVERIFY(OnlinePriceUpdater::keepsOfficial(official, online, official));
    QVERIFY(!OnlinePriceUpdater::keepsOfficial(official, official, official));
    QVERIFY(!OnlinePriceUpdater::keepsOfficial(online, official, official));
    QVERIFY(!OnlinePriceUpdater::keepsOfficial(official, online, QString()));
}

void OnlinePriceUpdaterTest::testOfficialPrice()
{
    const auto from = QStringLiteral("EUR");
    const auto to = QStringLiteral("USD");
    MyMoneyPriceEntries entries;
    add(entries, 2, official);
    add(entries, 4, online);
    add(entries, 5, online);
    add(entries, 9, official);
    MyMoneyPriceList list;
    list.insert(MyMoneySecurityPair(from, to), entries);

    // the price of the day
    QCOMPARE(OnlinePriceUpdater::officialPrice(list, from, to, QDate(2026, 3, 9), official).date(), QDate(2026, 3, 9));
    // the last one before the day, although another source has a price on the day
    QCOMPARE(OnlinePriceUpdater::officialPrice(list, from, to, QDate(2026, 3, 5), official).date(), QDate(2026, 3, 2));
    QCOMPARE(OnlinePriceUpdater::officialPrice(list, from, to, QDate(2026, 3, 20), official).date(), QDate(2026, 3, 9));
    // the other direction of the pair is found, too
    QCOMPARE(OnlinePriceUpdater::officialPrice(list, to, from, QDate(2026, 3, 5), official).date(), QDate(2026, 3, 2));
    // none before the first one, none of another source, none without an official source
    QVERIFY(!OnlinePriceUpdater::officialPrice(list, from, to, QDate(2026, 3, 1), official).isValid());
    QVERIFY(!OnlinePriceUpdater::officialPrice(list, from, to, QDate(2026, 3, 9), manual).isValid());
    QVERIFY(!OnlinePriceUpdater::officialPrice(list, from, to, QDate(2026, 3, 9), QString()).isValid());
}

void OnlinePriceUpdaterTest::testRealMoneyAccount()
{
    QVERIFY(OnlinePriceUpdater::isRealMoneyAccount(eMyMoney::Account::Type::Checkings));
    QVERIFY(OnlinePriceUpdater::isRealMoneyAccount(eMyMoney::Account::Type::CreditCard));
    QVERIFY(!OnlinePriceUpdater::isRealMoneyAccount(eMyMoney::Account::Type::Income));
    QVERIFY(!OnlinePriceUpdater::isRealMoneyAccount(eMyMoney::Account::Type::Expense));
    QVERIFY(!OnlinePriceUpdater::isRealMoneyAccount(eMyMoney::Account::Type::Stock));
}

void OnlinePriceUpdaterTest::testOwnSource()
{
    const QString fallback(QStringLiteral("KMyMoney Currency"));
    MyMoneyPriceEntries entries;
    QCOMPARE(OnlinePriceUpdater::ownSource(entries, official), fallback);

    add(entries, 1, online);
    add(entries, 2, official);
    add(entries, 3, official);
    QCOMPARE(OnlinePriceUpdater::ownSource(entries, official), online);

    MyMoneyPriceEntries byHand;
    add(byHand, 1, manual);
    add(byHand, 2, official);
    QCOMPARE(OnlinePriceUpdater::ownSource(byHand, official), fallback);

    MyMoneyPriceEntries fixedRate;
    add(fixedRate, 1, builtIn);
    add(fixedRate, 2, official);
    QCOMPARE(OnlinePriceUpdater::ownSource(fixedRate, official), fallback);

    MyMoneyPriceEntries onlyOfficial;
    add(onlyOfficial, 1, official);
    QCOMPARE(OnlinePriceUpdater::ownSource(onlyOfficial, official), fallback);
}
