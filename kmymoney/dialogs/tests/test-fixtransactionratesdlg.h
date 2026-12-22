/*
    SPDX-FileCopyrightText: 2026 Eric Stevens <hilderic@stevensvanham.eu>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef TESTFIXTRANSACTIONRATESDLG_H
#define TESTFIXTRANSACTIONRATESDLG_H

#include <QObject>

class FixTransactionRatesDlgTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cleanup();
    void testListsUnconvertedSplit();
    void testRateOfALaterDay();
};

#endif
