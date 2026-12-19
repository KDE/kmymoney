/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef EXCHANGERATETOOLTIP_H
#define EXCHANGERATETOOLTIP_H

// ----------------------------------------------------------------------------
// QT Includes

#include <QString>

// ----------------------------------------------------------------------------
// Project Includes

class MultiCurrencyEdit;
class QDate;

/**
 * Returns the text for the tooltip of @a amountEdit that tells how the exchange rate of
 * its amounts relates to the price list on @a date: whether it is the rate of a stored
 * price (and which one) or not. The text is worked out from the amounts and the price list
 * only. An empty string is returned if @a amountEdit has a single currency or no amount.
 */
QString exchangeRateToolTip(const MultiCurrencyEdit* amountEdit, const QDate& date);

#endif
