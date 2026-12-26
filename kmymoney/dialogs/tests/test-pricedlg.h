/*
    SPDX-FileCopyrightText: 2026 Eric Stevens <hilderic@stevensvanham.eu>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef TESTPRICEDLG_H
#define TESTPRICEDLG_H

#include <QObject>

class PriceDlgTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cleanup();
    void testPriceAddedLaterIsSortedByDate();
};

#endif
