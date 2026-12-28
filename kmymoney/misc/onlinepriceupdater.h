/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef ONLINEPRICEUPDATER_H
#define ONLINEPRICEUPDATER_H

#include "kmm_webconnect_export.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDate>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

// ----------------------------------------------------------------------------
// Project Includes

#include <alkimia/alkonlinequote.h>

#include "mymoneyenums.h"
#include "mymoneyprice.h"

/**
 * Updates the prices of all securities and currencies that have an online
 * source configured, without any user interaction.
 *
 * The quotes are requested one after the other. A failed quote is only
 * reported in the result, it never changes the configuration of the
 * security. All dates a source returns for a request are stored, but only
 * the days for which the file has no price yet: an existing price, entered
 * manually or downloaded earlier, is never replaced. The received prices are
 * stored in a single transaction once all quotes have been processed.
 *
 * The user may name one online source as the official one for exchange rates,
 * see setOfficialSource(). An official run asks that source for the currency
 * pairs. Its rate replaces the rate another online source delivered for the
 * same day, and is never replaced by such a source. Prices which do not come
 * from an online source are not touched.
 */
class KMM_WEBCONNECT_EXPORT OnlinePriceUpdater : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(OnlinePriceUpdater)

public:
    struct Request {
        QString kmmId; ///< id of the security or "<from> <to>" for a currency pair
        QString symbol; ///< identifier used by the online source
        QString name; ///< name used in messages
        QString source; ///< name of the online source
    };

    enum class Run {
        Daily, ///< all prices from their own source, only missing days are stored
        Official, ///< the currency pairs from the official source
    };

    explicit OnlinePriceUpdater(QObject* parent = nullptr);
    ~OnlinePriceUpdater() override;

    bool isRunning() const;

    /** The kind of the running or last run. */
    Run run() const;

    /**
     * Names the online source whose exchange rates prevail, empty for none.
     * Takes effect with the next start().
     */
    void setOfficialSource(const QString& source);

    /** Describes the rates the last official run replaced, one entry for each. */
    QStringList replacements() const;

    /**
     * Returns true for the types of account that hold money, as opposed to categories and investments.
     */
    static bool isRealMoneyAccount(eMyMoney::Account::Type type);

    /**
     * Returns the price of the official source @a officialSource for the currencies @a from and @a to
     * (in either direction) that is valid for @a date: the price of that day, or if there is none the
     * last one of an earlier day. A price of another source for the day does not count. Returns an
     * invalid price if there is none, also without an official source. @a priceList is the list of
     * prices of the file, so that a caller that asks for many days gets it once.
     */
    static MyMoneyPrice
    officialPrice(const MyMoneyPriceList& priceList, const QString& from, const QString& to, const QDate& date, const QString& officialSource);

    /** Returns true if @a source is the name of an online quote source. */
    static bool isOnlineSource(const QString& source);

    /**
     * Returns true if a rate of the official source takes the place of a stored one
     * with the source @a existingSource. @a existingIsOnline tells whether that is
     * an online source: prices entered by hand or taken from transactions stay, and so
     * do the fixed rates of replaced currencies.
     */
    static bool officialReplaces(const QString& existingSource, const QString& officialSource, bool existingIsOnline);

    /**
     * Returns true if the stored rate with @a existingSource must not be overwritten by
     * one from @a newSource, because the stored one is the official rate.
     */
    static bool keepsOfficial(const QString& existingSource, const QString& newSource, const QString& officialSource);

    /**
     * Returns the source to ask for the quotes of a pair with the prices @a entries:
     * that of the newest price which does not come from the official source, as that
     * one is asked anyway.
     */
    static QString ownSource(const MyMoneyPriceEntries& entries, const QString& officialSource);

    /** Returns the day on which an official run stored prices in the file, if any. */
    QDate lastOfficialUpdateDate() const;

    /**
     * Returns the day on which an update stored prices in the file
     * currently loaded, or an invalid date if there is none.
     */
    QDate lastUpdateDate() const;

public Q_SLOTS:
    /**
     * Starts the update. Does nothing if an update is already running, or for an
     * official run without an official source.
     */
    void start(OnlinePriceUpdater::Run kind = OnlinePriceUpdater::Run::Daily);

    /**
     * Stops a running update without storing anything. Use this when the
     * file is closed while an update is running.
     */
    void cancel();

Q_SIGNALS:
    /**
     * Emitted when the update is complete and the prices have been stored.
     * @a updated is the number of stored prices, @a failed contains the
     * names of the quotes that could not be retrieved. @a storeFailed is
     * true if the file stayed busy (another transaction was active) or
     * the prices could not be stored for another reason.
     */
    void finished(int updated, const QStringList& failed, bool storeFailed);

private Q_SLOTS:
    void launchNext();
    void slotQuote(const QString& kmmId, const QString& symbol, const QDate& date, double price);
    void slotFailed(const QString& kmmId, const QString& symbol);
    void slotRequestComplete();
    void tryStore();

private:
    /**
     * Returns the quotes to request for the file currently loaded: the
     * securities in use by an open investment account and the currency
     * pairs that are still in use, each with its configured online source.
     */
    QList<Request> collectRequests() const;

    /**
     * Converts a quote received for @a kmmId into a price. The returned
     * price is invalid if the quote cannot be used.
     */
    MyMoneyPrice priceFromQuote(const QString& kmmId, const QDate& quoteDate, double quote, const QString& source) const;

    bool isCurrent(const QString& kmmId) const;
    void finishCurrent();
    void finish();

    /**
     * Stores the received prices. Returns false, and stores nothing, if the
     * file is busy with another transaction or the prices cannot be added.
     */
    bool storePrices(int& stored);

    QString ownSourceOf(const MyMoneySecurityPair& pair, const MyMoneyPrice& latest) const;

    AlkOnlineQuote m_quote;
    QTimer m_timeout;
    QTimer m_settle;
    QTimer m_retryStore;
    QList<Request> m_requests;
    QList<MyMoneyPrice> m_prices;
    QStringList m_failed;
    QList<MyMoneyPrice> m_received;
    int m_current;
    int m_storeAttempts;
    bool m_running;
    bool m_inLaunch;
    bool m_launchDeferred;
    bool m_currentFailed;
    bool m_currentDone;
    Run m_run;
    QString m_officialSource;
    QStringList m_replacements;
};

#endif // ONLINEPRICEUPDATER_H
