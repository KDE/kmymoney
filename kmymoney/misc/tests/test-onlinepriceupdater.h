/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef TESTONLINEPRICEUPDATER_H
#define TESTONLINEPRICEUPDATER_H

#include <QObject>

class OnlinePriceUpdaterTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testOfficialReplaces();
    void testKeepsOfficial();
    void testOwnSource();
    void testOfficialPrice();
    void testRealMoneyAccount();
};

#endif
