/*
    SPDX-FileCopyrightText: 2026 Eric Stevens <hilderic@stevensvanham.eu>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef KFIXTRANSACTIONRATESDLG_H
#define KFIXTRANSACTIONRATESDLG_H

#include "kmm_extended_dialogs_export.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDate>
#include <QDialog>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

// ----------------------------------------------------------------------------
// Project Includes

#include "mymoneymoney.h"

namespace Ui {
class KFixTransactionRatesDlg;
}

/**
 * Recalculates the exchange rate of the splits of transactions in a foreign
 * currency from the prices stored in the file.
 *
 * The amount of a transaction (the value of its splits) is kept. For each split in an
 * account of another currency, the amount in the currency of the account (the shares)
 * and the price are calculated from the price of the official source for the day of the
 * transaction, or the newest price of any source on or before it. The splits to change
 * are shown first and the user selects the ones to apply. A split in an account that
 * holds money, such as a bank account, is not listed: its amount is the amount of the bank.
 */
class KMM_EXTENDED_DIALOGS_EXPORT KFixTransactionRatesDlg : public QDialog
{
    Q_OBJECT
    Q_DISABLE_COPY(KFixTransactionRatesDlg)

public:
    explicit KFixTransactionRatesDlg(QWidget* parent = nullptr);
    ~KFixTransactionRatesDlg() override;

private Q_SLOTS:
    void slotScan();
    void slotApply();
    void slotSelectAll();
    void slotSelectNone();
    void slotUpdateSummary();

private:
    struct Change {
        QString transactionId;
        QString splitId;
        QStringList sourceSplitIds; ///< splits in the currency of the transaction, their price is reset to 1
        QDate date;
        QString accountName;
        QString transactionCurrency;
        QString accountCurrency;
        MyMoneyMoney value; ///< amount in the currency of the transaction
        MyMoneyMoney oldShares;
        MyMoneyMoney newShares;
        MyMoneyMoney newPrice;
        MyMoneyMoney rate; ///< units of the account currency for one unit of the transaction currency
        int precision;
        bool manual;
        bool reconciled;
        QString currentSource; ///< where the rate of the split comes from now: the note of the split, empty if it has none
        bool unconverted = false; ///< the amounts are equal, the rate is one
        QString priceSource; ///< source of the price the new rate comes from
        QDate priceDate; ///< date of that price
    };

    QList<Change> collectChanges() const;
    void setSelected(bool selected);

    std::unique_ptr<Ui::KFixTransactionRatesDlg> ui;
    QList<Change> m_changes;
};

#endif
