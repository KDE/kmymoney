/*
    SPDX-FileCopyrightText: 2002-2019 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-FileCopyrightText: 2004 Kevin Tambascio <ktambascio@users.sourceforge.net>
    SPDX-FileCopyrightText: 2005-2006 Ace Jones <acejones@users.sourceforge.net>
    SPDX-FileCopyrightText: 2017-2018 Łukasz Wojniłowicz <lukasz.wojnilowicz@gmail.com>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef MYMONEYSPLIT_H
#define MYMONEYSPLIT_H

#include "kmm_mymoney_export.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QMetaType>

// ----------------------------------------------------------------------------
// KDE Includes

// ----------------------------------------------------------------------------
// Project Includes

#include "mymoneyobject.h"
#include "mymoneykeyvaluecontainer.h"

class QString;
class QDate;

class MyMoneyMoney;
class MyMoneyTransaction;

namespace eMyMoney {
namespace Split {
enum class InvestmentTransactionType;
enum class State;
enum class Action;
}
}

/**
  * @author Thomas Baumgart
  * @author Łukasz Wojniłowicz
  */

/**
  * This class represents a split of a transaction.
  */
class MyMoneySplitPrivate;
class KMM_MYMONEY_EXPORT MyMoneySplit : public MyMoneyObject, public MyMoneyKeyValueContainer
{
    Q_DECLARE_PRIVATE_D(MyMoneyObject::d_ptr, MyMoneySplit)

    KMM_MYMONEY_UNIT_TESTABLE

public:

    MyMoneySplit();
    explicit MyMoneySplit(const QString &id);

    MyMoneySplit(const QString& id,
                 const MyMoneySplit& other);

    MyMoneySplit(const MyMoneySplit & other);
    MyMoneySplit(MyMoneySplit && other);
    MyMoneySplit & operator=(MyMoneySplit other);
    friend void swap(MyMoneySplit& first, MyMoneySplit& second);

    ~MyMoneySplit();

    bool operator == (const MyMoneySplit&) const;

    /**
     * Returns a copy of the MyMoneySplit where the sign of
     * shares and value is inverted.
     */
    MyMoneySplit operator-() const;

    MyMoneyMoney shares() const;
    void setShares(const MyMoneyMoney& shares);

    void negateShares();

    /**
     * This method returns the price that may have been calculated.
     * If the member m_price is not zero its value is returned.
     * Otherwise, if m_shares is not zero the quotient of
     * m_value / m_shares is returned. If m_values equals to
     * zero, 1 will be returned.
     */
    MyMoneyMoney possiblyCalculatedPrice() const;

    /**
     * This method returns the stored price.
     */
    MyMoneyMoney price() const;
    void setPrice(const MyMoneyMoney& price);

    MyMoneyMoney value() const;
    MyMoneyMoney value(const QString& transactionCurrencyId, const QString& splitCurrencyId) const;

    /**
     * Required to have (direct) access to the MyMoneyKeyValueContainer::value() method.
     */
    QString value(const QString& key) const;

    /**
     * Required to have (direct) access to the MyMoneyKeyValueContainer::setValue() method.
     */
    void setValue(const QString& key, const QString& value, const QString& defaultValue = QString());
    void setValue(const MyMoneyMoney& value);

    /**
     * The key of the note on a split in an account of another currency that tells
     * which stored price its exchange rate was taken from. The value is
     * "<date of the price>|<source of the price>".
     *
     * The note is a statement of whoever applied the price, it is never derived
     * from the amounts. Code that takes a rate from the price list sets it with
     * setExchangeRateOrigin() before it adds or modifies the transaction. The
     * note of a split in an account of the currency of the transaction, or in an
     * investment account, is removed when the transaction is stored.
     */
    static QString exchangeRateKey();

    /**
     * Notes that the exchange rate of this split was taken from the stored price
     * of @a priceDate and @a source. See exchangeRateKey().
     */
    void setExchangeRateOrigin(const QDate& priceDate, const QString& source);

    /**
     * Removes the note and the mark set by setExchangeRateOrigin().
     */
    void clearExchangeRateOrigin();

    /**
     * Reads the note. Returns false if the split has none.
     */
    bool exchangeRateOrigin(QDate& priceDate, QString& source) const;

    /**
     * Returns the note as it is stored, an empty string if there is none.
     */
    QString exchangeRateOriginText() const;

    /**
     * Returns true if the note was set by setExchangeRateOrigin() and not
     * checked yet by MyMoneyFile when the transaction was stored.
     */
    bool isExchangeRateOriginMarked() const;

    /**
     * Replaces the note by @a text, which is removed if empty, and removes the mark.
     * This is for MyMoneyFile, other code uses setExchangeRateOrigin().
     */
    void storeExchangeRateOriginText(const QString& text);
    /**
      * This method is used to set either the shares or the value depending on
      * the currencies assigned to the split/account and the transaction.
      *
      * If @p transactionCurrencyId equals @p splitCurrencyId this method
      * calls setValue(MyMoneyMoney) otherwise setShares(MyMoneyMoney).
      *
      * @param value the value to be assigned
      * @param transactionCurrencyId the id of the currency assigned to the transaction
      * @param splitCurrencyId the id of the currency assigned to the split (i.e. the
      *                        the id of the currency assigned to the account that is
      *                        referenced by the split)
      */
    void setValue(const MyMoneyMoney& value, const QString& transactionCurrencyId, const QString& splitCurrencyId);

    void negateValue();

    QString accountId() const;
    void setAccountId(const QString& account);

    QString costCenterId() const;
    void setCostCenterId(const QString& costCenter);

    QString memo() const;
    void setMemo(const QString& memo);

    eMyMoney::Split::State reconcileFlag() const;
    void setReconcileFlag(const eMyMoney::Split::State flag);

    QDate reconcileDate() const;
    void setReconcileDate(const QDate& date);

    QString payeeId() const;
    void setPayeeId(const QString& payee);

    QList<QString> tagIdList() const;
    void setTagIdList(const QList<QString>& tagList);

    QString action() const;
    void setAction(const QString& action);
    void setAction(eMyMoney::Split::InvestmentTransactionType type);
    eMyMoney::Split::InvestmentTransactionType investmentTransactionType() const;
    static eMyMoney::Split::Action actionStringToAction(const QString& text);

    bool isAmortizationSplit() const;
    bool isInterestSplit() const;

    QString number() const;
    void setNumber(const QString& number);

    bool isAutoCalc() const;

    QString bankID() const;
    void setBankID(const QString& bankID);

    QString transactionId() const;
    void setTransactionId(const QString& id);

    /**
    * returns @a true if this its a transaction matched against an imported
    * transaction. The imported and matched transaction can be extracted
    * using matchedTransaction() and can be removed using removeMatch().
     */
    bool isMatched() const;

    /**
     * add an imported transaction @p t as matching transaction. Any previously
     * added transaction will be overridden. @p t.isImported() must return true,
     * otherwise the transaction is not stored.
     */
    void addMatch(const MyMoneyTransaction& t);

    /**
     * remove the data of the imported transaction added with addMatch().
     */
    void removeMatch();

    /**
     * Return the matching imported transaction. If no such transaction
     * is available (isMatched() returns false) an empty transaction is returned.
     */
    MyMoneyTransaction matchedTransaction() const;

    /**
     * This method replaces all occurrences of id @a oldId with
     * @a newId.  All other ids are not changed.
     *
     * @return true if any change has been performed
     * @return false if nothing has been modified
     */
    bool replaceId(const QString& newId, const QString& oldId);

    /**
     * This method checks that the sign of the shares matches the sign of the value
     *
     * @return true if shares and values are both positive or negative
     * @return false if that is not the case
     */
    bool signsValid() const;

    static QString actionName(eMyMoney::Split::Action action);
    static QString actionI18nName(eMyMoney::Split::Action action);
    static QString actionI18nName(const QString& text);
};


inline void swap(MyMoneySplit& first, MyMoneySplit& second) // krazy:exclude=inline
{
    using std::swap;
    swap(first.MyMoneyObject::d_ptr, second.MyMoneyObject::d_ptr);
    swap(first.MyMoneyKeyValueContainer::d_ptr, second.MyMoneyKeyValueContainer::d_ptr);
}

inline MyMoneySplit::MyMoneySplit(MyMoneySplit && other) : MyMoneySplit() // krazy:exclude=inline
{
    swap(*this, other);
}

inline MyMoneySplit & MyMoneySplit::operator=(MyMoneySplit other) // krazy:exclude=inline
{
    swap(*this, other);
    return *this;
}

/**
  * Make it possible to hold @ref MyMoneySplit objects inside @ref QVariant objects.
  */
Q_DECLARE_METATYPE(MyMoneySplit)

#endif
