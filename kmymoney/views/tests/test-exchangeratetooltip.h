/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef TESTEXCHANGERATETOOLTIP_H
#define TESTEXCHANGERATETOOLTIP_H

#include <QObject>

class ExchangeRateToolTipTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void testSingleCurrency();
    void testNoAmount();
    void testNoPrice();
    void testRateOfPrice();
    void testRateOfInversePrice();
    void testDifferentRate();
    void testPriceOfEarlierDate();
    void testStoredOrigin();
};

#endif
