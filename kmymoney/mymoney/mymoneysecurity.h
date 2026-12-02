/*
    SPDX-FileCopyrightText: 2005-2019 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-FileCopyrightText: 2017-2018 Łukasz Wojniłowicz <lukasz.wojnilowicz@gmail.com>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef MYMONEYSECURITY_H
#define MYMONEYSECURITY_H

#include "kmm_mymoney_export.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QMetaType>

// ----------------------------------------------------------------------------
// KDE Includes

// ----------------------------------------------------------------------------
// Project Includes

#include "mymoneykeyvaluecontainer.h"
#include "mymoneyobject.h"
#include <alkimia/alkonlinequotesource.h>
#include <alkimia/alkvalue.h>

class QString;

namespace eMyMoney {
namespace Security {
enum class Type;
}
}

/**
  * Class that holds all the required information about a security that the user
  * has entered information about. A security can be a stock, a mutual fund, a bond
  * or a currency.
  *
  * @author Kevin Tambascio
  * @author Thomas Baumgart
  * @author Łukasz Wojniłowicz
  */

class MyMoneySecurityPrivate;
class KMM_MYMONEY_EXPORT MyMoneySecurity : public MyMoneyObject, public MyMoneyKeyValueContainer
{
    Q_DECLARE_PRIVATE_D(MyMoneyObject::d_ptr, MyMoneySecurity)

    KMM_MYMONEY_UNIT_TESTABLE

public:
    MyMoneySecurity();
    explicit MyMoneySecurity(const QString &id);

    explicit MyMoneySecurity(const QString& id,
                             const QString& name,
                             const QString& symbol = QString(),
                             const int smallestCashFraction = 100,
                             const int smallestAccountFraction = 0,
                             const int pricePrecision = 4);

    MyMoneySecurity(const QString& id,
                    const MyMoneySecurity& other);

    MyMoneySecurity(const MyMoneySecurity & other);
    MyMoneySecurity(MyMoneySecurity && other);
    MyMoneySecurity & operator=(MyMoneySecurity other);
    friend void swap(MyMoneySecurity& first, MyMoneySecurity& second);

    ~MyMoneySecurity();

    bool operator < (const MyMoneySecurity&) const;

    /**
      * This operator tests for equality of two MyMoneySecurity objects
      */
    bool operator == (const MyMoneySecurity&) const;

    /**
      * This operator tests for inequality of this MyMoneySecurity object
      * and the one passed by @p r
      *
      * @param r the right side of the comparison
      */
    bool operator != (const MyMoneySecurity& r) const;

    QString name() const;
    void setName(const QString& str);

    QString tradingSymbol() const;
    void setTradingSymbol(const QString& str);

    /**
     * Returns the default symbol to use for online quotes when a security
     * has no @c kmm-online-id override.
     * @sa onlineQuoteId()
     */
    QString defaultOnlineQuoteId(AlkOnlineQuoteSource::IdSelector idBy, const QString& symbol, const QString& identification, const QString& name) const;

    /**
     * Returns the default symbol to use for online quotes when this security
     * has no @c kmm-online-id override. For instance, when @a idBy is
     * @a Symbol, then this method would return "AAPL" for Apple Inc.
     *
     * @sa onlineQuoteId()
     */
    QString defaultOnlineQuoteId(AlkOnlineQuoteSource::IdSelector idBy) const;

    /**
     * Returns the actual symbol to use for online quotes. For instance, when
     * @a idBy is @a Symbol, then this method could return "BRK-B" for
     * Berkshire Hathaway Class B shares even though the brokerage refers to
     * it as "BRKB", by setting @c kmm-online-id.
     */
    QString onlineQuoteId(AlkOnlineQuoteSource::IdSelector idBy) const;

    eMyMoney::Security::Type securityType() const;
    void setSecurityType(const eMyMoney::Security::Type s);

    bool isCurrency() const;

    AlkValue::RoundingMethod roundingMethod() const;
    void setRoundingMethod(const AlkValue::RoundingMethod rnd);

    QString tradingMarket() const;
    void setTradingMarket(const QString& str);

    QString tradingCurrency() const;
    void setTradingCurrency(const QString& str);

    int smallestAccountFraction() const;
    void setSmallestAccountFraction(const int sf);

    int smallestCashFraction() const;
    void setSmallestCashFraction(const int cf);

    int pricePrecision() const;
    void setPricePrecision(const int pp);

    /**
     * This method is used to convert the internal representation of
     * a security type into a human readable format
     *
     * @param securityType enumerated representation of the security type.
     *                     For possible values, see MyMoneySecurity::eSECURITYTYPE
     *
     * @return QString representing the human readable form
     */
    static QString securityTypeToString(const eMyMoney::Security::Type securityType);

    /**
     * This method is used to convert the internal representation of
     * an rounding method into a human readable format
     *
     * @param roundingMethod enumerated representation of the rounding method.
     *                     For possible values, see AlkValue::RoundingMethod
     *
     * @return QString representing the human readable form
     */
    static QString roundingMethodToString(const AlkValue::RoundingMethod roundingMethod);
};

inline void swap(MyMoneySecurity& first, MyMoneySecurity& second) // krazy:exclude=inline
{
    using std::swap;
    swap(first.MyMoneyObject::d_ptr, second.MyMoneyObject::d_ptr);
    swap(first.MyMoneyKeyValueContainer::d_ptr, second.MyMoneyKeyValueContainer::d_ptr);
}

inline MyMoneySecurity::MyMoneySecurity(MyMoneySecurity && other) : MyMoneySecurity() // krazy:exclude=inline
{
    swap(*this, other);
}

inline MyMoneySecurity & MyMoneySecurity::operator=(MyMoneySecurity other) // krazy:exclude=inline
{
    swap(*this, other);
    return *this;
}


/**
  * Make it possible to hold @ref MyMoneySecurity objects inside @ref QVariant objects.
  */
Q_DECLARE_METATYPE(MyMoneySecurity)

#endif
