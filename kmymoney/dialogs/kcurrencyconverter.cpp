/*
    SPDX-FileCopyrightText: 2024 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "kcurrencyconverter.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDate>
#include <QMap>
#include <QPair>
#include <QPointer>
#include <QString>

// ----------------------------------------------------------------------------
// KDE Includes

// ----------------------------------------------------------------------------
// Project Includes

#include "amountedit.h"
#include "kcurrencycalculator.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"

// the currencies of the shares and the value, and the date the rate belongs to
typedef QPair<QPair<QString, QString>, QDate> CacheKey;

class KCurrencyConverterPrivate
{
    Q_DISABLE_COPY(KCurrencyConverterPrivate)
    Q_DECLARE_PUBLIC(KCurrencyConverter)

public:
    explicit KCurrencyConverterPrivate(KCurrencyConverter* qq)
        : q_ptr(qq)
    {
    }

    KCurrencyConverter* q_ptr;
    QMap<CacheKey, MyMoneyMoney> m_prices;
    QMap<CacheKey, PriceOrigin> m_origins;
};

KCurrencyConverter::KCurrencyConverter()
    : d_ptr(new KCurrencyConverterPrivate(this))
{
}

KCurrencyConverter::~KCurrencyConverter()
{
    Q_D(KCurrencyConverter);
    delete d;
}

MyMoneyMoney KCurrencyConverter::updateRate(MultiCurrencyEdit* amountEdit, const QDate& date, PriceOrigin* origin)
{
    // no need to do anything when the same currency is used
    if (!amountEdit->hasMultipleCurrencies()) {
        if (origin) {
            *origin = PriceOrigin();
        }
        return MyMoneyMoney::ONE;
    }

    Q_D(KCurrencyConverter);
    QPointer<KCurrencyCalculator> calc;

    MyMoneyMoney fromValue;
    MyMoneyMoney toValue;
    MyMoneySecurity fromSecurity;
    MyMoneySecurity toSecurity;

    const auto state = amountEdit->displayState();
    const int fraction = MyMoneyMoney::precToDenom(amountEdit->precision(state));
    const CacheKey cacheKey = qMakePair(qMakePair(amountEdit->sharesCommodity().id(), amountEdit->valueCommodity().id()), date);

    switch (state) {
    case MultiCurrencyEdit::DisplayShares:
        fromValue = amountEdit->shares();
        toValue = amountEdit->value();
        fromSecurity = amountEdit->sharesCommodity();
        toSecurity = amountEdit->valueCommodity();
        break;

    case MultiCurrencyEdit::DisplayValue:
        fromValue = amountEdit->value();
        toValue = amountEdit->shares();
        fromSecurity = amountEdit->valueCommodity();
        toSecurity = amountEdit->sharesCommodity();
        break;
    }

    MyMoneyMoney rate = amountEdit->initialExchangeRate();
    // the origin of the rate the widget has already is the one the caller knows
    PriceOrigin rateOrigin = origin ? *origin : PriceOrigin();
    bool foundCachedValue = (amountEdit->lastChangedByUser() != AmountEdit::SharesChanged);

    // invert rate if needed
    switch (state) {
    case MultiCurrencyEdit::DisplayShares:
        break;
    case MultiCurrencyEdit::DisplayValue:
        rate = MyMoneyMoney::ONE / rate;
        break;
    }

    if (rate == MyMoneyMoney::ONE) {
        foundCachedValue = false;
        if (d->m_prices.contains(cacheKey)) {
            rate = d->m_prices.value(cacheKey);
            rateOrigin = d->m_origins.value(cacheKey);
            if (state == MultiCurrencyEdit::DisplayValue) {
                rate = MyMoneyMoney::ONE / rate;
            }
        } else {
            const auto price = MyMoneyFile::instance()->price(fromSecurity.id(), toSecurity.id(), date);
            rate = price.rate(toSecurity.id());
            rateOrigin = price.isValid() ? PriceOrigin{price.date(), price.source()} : PriceOrigin();
        }
        if (rate != MyMoneyMoney::ONE) {
            foundCachedValue = true;
        }
        toValue *= rate;
    }

    if (!foundCachedValue || (amountEdit->lastChangedByUser() == AmountEdit::SharesChanged)) {
        calc = new KCurrencyCalculator(fromSecurity, toSecurity, fromValue, toValue, date, fraction, amountEdit->widget());
        calc->blockSignalsDuringUpdate(true);

        if (calc->exec() == QDialog::Accepted) {
            if (calc) {
                rate = calc->price();
                // the user confirmed or entered the rate
                rateOrigin = PriceOrigin();
            }
        }
    }

    // invert rate if needed
    switch (state) {
    case MultiCurrencyEdit::DisplayShares:
        break;
    case MultiCurrencyEdit::DisplayValue:
        rate = MyMoneyMoney::ONE / rate;
        break;
    }

    d->m_prices[cacheKey] = rate;
    d->m_origins[cacheKey] = rateOrigin;
    if (origin) {
        *origin = rateOrigin;
    }
    return rate;
}
