/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef EXCHANGERATETOOLTIP_H
#define EXCHANGERATETOOLTIP_H

// ----------------------------------------------------------------------------
// QT Includes

#include <QDate>
#include <QString>

// ----------------------------------------------------------------------------
// Project Includes

class MultiCurrencyEdit;

/**
 * Returns the text for the tooltip of @a amountEdit that tells how the exchange rate of
 * its amounts relates to the price list on @a date: whether it is the rate of a stored
 * price (and which one) or not. The text is worked out from the amounts and the price list
 * only, unless the note about the origin of the rate is given: if @a originDate is valid,
 * the rate was taken from the stored price of that date and @a originSource, and the text says so.
 * An empty string is returned if @a amountEdit has a single currency or no amount.
 */
QString exchangeRateToolTip(const MultiCurrencyEdit* amountEdit, const QDate& date, const QDate& originDate = QDate(), const QString& originSource = QString());

#endif
