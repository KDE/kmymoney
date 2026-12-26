/*
    SPDX-FileCopyrightText: 2026 Eric Stevens <hilderic@stevensvanham.eu>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test-pricedlg.h"

#include <QCheckBox>
#include <QTest>
#include <QTreeView>

#include "kmymoneypricedlg.h"
#include "mymoneyenums.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"

QTEST_MAIN(PriceDlgTest)

namespace {
// invented data: the price of one euro in dollar
void addPrice(int day)
{
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addPrice(
        MyMoneyPrice(QStringLiteral("EUR"), QStringLiteral("USD"), QDate(2026, 3, day), MyMoneyMoney(110, 100), QStringLiteral("Test source")));
    ft.commit();
}

QList<int> shownDays(const QAbstractItemModel* model)
{
    QList<int> days;
    for (int row = 0; row < model->rowCount(); ++row) {
        days.append(model->index(row, 0).data(eMyMoney::Model::PriceDateRole).toDate().day());
    }
    return days;
}
}

void PriceDlgTest::cleanup()
{
    MyMoneyFile::instance()->unload();
}

void PriceDlgTest::testPriceAddedLaterIsSortedByDate()
{
    MyMoneyFileTransaction ft;
    MyMoneyFile::instance()->addCurrency(MyMoneySecurity(QStringLiteral("EUR"), QStringLiteral("Euro")));
    MyMoneyFile::instance()->addCurrency(MyMoneySecurity(QStringLiteral("USD"), QStringLiteral("US Dollar")));
    ft.commit();
    addPrice(2);
    addPrice(6);

    KMyMoneyPriceDlg dlg(nullptr);
    dlg.findChild<QCheckBox*>(QStringLiteral("m_showAllPrices"))->setChecked(true);
    const auto model = dlg.findChild<QTreeView*>(QStringLiteral("m_priceList"))->model();
    QCOMPARE(shownDays(model), (QList<int>{2, 6}));

    // a price added while the dialog is open takes its place by its date
    addPrice(4);
    QCOMPARE(shownDays(model), (QList<int>{2, 4, 6}));
}
