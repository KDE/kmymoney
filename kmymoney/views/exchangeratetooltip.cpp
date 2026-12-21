/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "exchangeratetooltip.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDate>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KLocalizedString>

// ----------------------------------------------------------------------------
// Project Includes

#include "multicurrencyedit.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"
#include "mymoneyutils.h"

QString exchangeRateToolTip(const MultiCurrencyEdit* amountEdit, const QDate& date, const QDate& originDate, const QString& originSource)
{
    if (!amountEdit->hasMultipleCurrencies() || !date.isValid()) {
        return QString();
    }

    const auto value = amountEdit->value();
    const auto shares = amountEdit->shares();
    if (value.isZero() || shares.isZero()) {
        return QString();
    }

    const auto from = amountEdit->valueCommodity();
    const auto to = amountEdit->sharesCommodity();
    const auto rateText = (shares / value).formatMoney(QString(), 6);

    // the code that applied the price knows where the rate comes from, the amounts are rounded and say less
    if (originDate.isValid()) {
        MyMoneyPrice originPrice;
        try {
            originPrice = MyMoneyFile::instance()->price(from.id(), to.id(), originDate);
        } catch (const MyMoneyException&) {
        }
        return i18nc("@info:tooltip %1 rate, %2 currency to, %3 currency from, %4 source, %5 date",
                     "Exchange rate %1 %2 per %3, taken from the price list: %4 of %5.",
                     originPrice.isValid() ? originPrice.rate(to.id()).formatMoney(QString(), 6) : rateText,
                     to.id(),
                     from.id(),
                     originSource,
                     MyMoneyUtils::formatDate(originDate));
    }

    MyMoneyPrice price;
    try {
        price = MyMoneyFile::instance()->price(from.id(), to.id(), date);
    } catch (const MyMoneyException&) {
    }

    if (!price.isValid()) {
        return i18nc("@info:tooltip %1 rate, %2 currency to, %3 currency from",
                     "Exchange rate %1 %2 per %3. The price list has no price for this date, the rate was entered by hand.",
                     rateText,
                     to.id(),
                     from.id());
    }

    // the amounts are rounded, so a rate of the price list is recognized by the amounts it gives
    const auto fraction = MyMoneyMoney::precToDenom(amountEdit->precision(MultiCurrencyEdit::DisplayShares));
    const auto priceRate = price.rate(to.id());
    if ((value * priceRate).convert(fraction) == shares.convert(fraction)) {
        return i18nc("@info:tooltip %1 rate, %2 currency to, %3 currency from, %4 source, %5 date",
                     "Exchange rate %1 %2 per %3, taken from the price list: %4 of %5.",
                     rateText,
                     to.id(),
                     from.id(),
                     price.source(),
                     MyMoneyUtils::formatDate(price.date()));
    }

    return i18nc("@info:tooltip %1 rate, %2 currency to, %3 currency from, %4 rate of price list, %5 source, %6 date",
                 "Exchange rate %1 %2 per %3. It differs from the price list (%4 from %5 of %6), the rate was entered by hand.",
                 rateText,
                 to.id(),
                 from.id(),
                 priceRate.formatMoney(QString(), 6),
                 price.source(),
                 MyMoneyUtils::formatDate(price.date()));
}
