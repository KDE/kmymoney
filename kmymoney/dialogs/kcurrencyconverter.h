/*
    SPDX-FileCopyrightText: 2024 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef KCURRENCYCONVERTER_H
#define KCURRENCYCONVERTER_H

#include "kmm_base_dialogs_export.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDate>
#include <QString>

#include <qglobal.h>

// ----------------------------------------------------------------------------
// KDE Includes

// ----------------------------------------------------------------------------
// Project Includes

class MultiCurrencyEdit;
class MyMoneyMoney;

namespace Ui {
class KCurrencyConverter;
}

typedef qint64 signed64;

/**
 * The date and the source of the stored price an exchange rate was taken from.
 */
struct PriceOrigin {
    QDate date;
    QString source;

    bool isValid() const
    {
        return date.isValid();
    }
};

/**
 * @author Thomas Baumgart
 */

class KCurrencyConverterPrivate;
class KMM_BASE_DIALOGS_EXPORT KCurrencyConverter
{
    // Q_DISABLE_COPY(KCurrencyConverter)

public:
    KCurrencyConverter();
    ~KCurrencyConverter();

    /**
     * Returns the exchange rate of @a amountEdit for @a date. It is taken from the rate the widget has
     * already, from the rate used before for the same currencies, from the price list or, if there is
     * none, from the user in the currency calculator dialog.
     *
     * If @a origin is given, it tells where the rate was taken from: on entry the origin of the rate the
     * widget has already, on return the origin of the rate that is returned. The origin is valid if the rate
     * is a stored price of the price list, and not valid for a rate the user entered.
     */
    MyMoneyMoney updateRate(MultiCurrencyEdit* amountEdit, const QDate& date, PriceOrigin* origin = nullptr);

private:
    KCurrencyConverterPrivate* const d_ptr;
    Q_DECLARE_PRIVATE(KCurrencyConverter)
};

#endif // KCURRENCYCONVERTER_H
