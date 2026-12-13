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
const QString manual(QStringLiteral("KMyMoney"));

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
    QVERIFY(!OnlinePriceUpdater::officialReplaces(manual, official, true));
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

    MyMoneyPriceEntries onlyOfficial;
    add(onlyOfficial, 1, official);
    QCOMPARE(OnlinePriceUpdater::ownSource(onlyOfficial, official), fallback);
}
