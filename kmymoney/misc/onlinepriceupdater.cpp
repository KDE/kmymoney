/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "onlinepriceupdater.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDebug>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KLocalizedString>

// ----------------------------------------------------------------------------
// Project Includes

#include <alkimia/alkonlinequotesource.h>

#include "kmmonlinequotesprofilemanager.h"
#include "mymoneyaccount.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneysecurity.h"

namespace {
// quotes that have not been delivered after this time are given up
constexpr int quoteTimeout = 30000;
// time to wait for further quotes after the first one of a request has arrived
constexpr int settleTime = 500;
// number of days to ask for from sources that deliver a range of dates
constexpr int dateRangeDays = 7;

const QLatin1String financeQuoteName("Finance::Quote");
const QLatin1String defaultProfileName("kmymoney5");
// rates KMyMoney creates itself, such as the fixed rates of the currencies replaced by the euro,
// see MyMoneyFile::ancientCurrencies()
const QLatin1String builtInPriceSource("KMyMoney");
const QLatin1String doNotUpdateSource("Do not update");
const QLatin1String currencyPriceSource("KMyMoney Currency");
// key in the data file for the day of the last update that stored prices
const QLatin1String lastUpdateKey("kmm-last-auto-price-update");
const QLatin1String lastOfficialUpdateKey("kmm-last-official-price-update");
// an official run which was missed asks at most this many days back
constexpr int maxOfficialRangeDays = 30;
// the stored prices are retried when the file is busy, this often and this far apart
constexpr int maxStoreAttempts = 12;
constexpr int storeRetryInterval = 5000;

AlkOnlineQuotesProfile* quoteProfile(const QString& profileName)
{
    auto& manager = KMMOnlineQuotesProfileManager::instance();
    return manager.profile(profileName.isEmpty() ? QString(defaultProfileName) : profileName);
}

// a source the user has defined to keep a security or an exchange rate out of the update
bool isDoNotUpdateSource(const QString& source)
{
    return source.startsWith(doNotUpdateSource, Qt::CaseInsensitive);
}

// prices entered by hand, for example for a transaction in a foreign currency
bool isUserSource(const QString& source)
{
    return source == QLatin1String("User") || source == i18nc("@info price source", "User");
}

// whether the latest price of a pair allows the updater to fetch prices for it
bool isUpdatable(const MyMoneyPrice& price)
{
    if (!price.isValid()) {
        return true;
    }
    const auto source = price.source();
    return !isDoNotUpdateSource(source) && (isUserSource(source) || OnlinePriceUpdater::isOnlineSource(source));
}

// the latest price stored for exactly this direction (no inversion of the opposite one)
MyMoneyPrice latestStoredPrice(const MyMoneyPriceList& priceList, const MyMoneySecurityPair& pair)
{
    const auto it = priceList.constFind(pair);
    if (it == priceList.cend() || it.value().isEmpty()) {
        return MyMoneyPrice();
    }
    return it.value().last();
}

AlkOnlineQuotesProfile* profileForSource(const QString& source)
{
    return quoteProfile(source.startsWith(financeQuoteName) ? QString(financeQuoteName) : QString());
}
}

OnlinePriceUpdater::OnlinePriceUpdater(QObject* parent)
    : QObject(parent)
    , m_current(-1)
    , m_storeAttempts(0)
    , m_running(false)
    , m_inLaunch(false)
    , m_launchDeferred(false)
    , m_currentFailed(false)
    , m_currentDone(false)
    , m_run(Run::Daily)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(quoteTimeout + 5000);
    m_settle.setSingleShot(true);
    m_settle.setInterval(settleTime);
    m_retryStore.setSingleShot(true);
    m_retryStore.setInterval(storeRetryInterval);

    // No timeout is set on m_quote: Alkimia leaves its timer behind after the download, and the
    // application crashes when it fires. m_timeout gives up on a quote instead.
    m_quote.setUseSingleQuoteSignal(true);

    connect(&m_quote, &AlkOnlineQuote::quote, this, &OnlinePriceUpdater::slotQuote);
    connect(&m_quote, &AlkOnlineQuote::failed, this, &OnlinePriceUpdater::slotFailed);
    connect(&m_timeout, &QTimer::timeout, this, &OnlinePriceUpdater::slotRequestComplete);
    connect(&m_settle, &QTimer::timeout, this, &OnlinePriceUpdater::slotRequestComplete);
    connect(&m_retryStore, &QTimer::timeout, this, &OnlinePriceUpdater::tryStore);
}

OnlinePriceUpdater::~OnlinePriceUpdater() = default;

bool OnlinePriceUpdater::isRunning() const
{
    return m_running;
}

OnlinePriceUpdater::Run OnlinePriceUpdater::run() const
{
    return m_run;
}

void OnlinePriceUpdater::setOfficialSource(const QString& source)
{
    m_officialSource = source;
}

QStringList OnlinePriceUpdater::replacements() const
{
    return m_replacements;
}

bool OnlinePriceUpdater::isOnlineSource(const QString& source)
{
    if (source == currencyPriceSource || source.startsWith(financeQuoteName)) {
        return true;
    }
    return !source.isEmpty() && profileForSource(source)->quoteSources().contains(source);
}

bool OnlinePriceUpdater::officialReplaces(const QString& existingSource, const QString& officialSource, bool existingIsOnline)
{
    return !officialSource.isEmpty() && existingSource != officialSource && existingSource != builtInPriceSource && existingIsOnline;
}

bool OnlinePriceUpdater::keepsOfficial(const QString& existingSource, const QString& newSource, const QString& officialSource)
{
    return !officialSource.isEmpty() && existingSource == officialSource && newSource != officialSource;
}

QString OnlinePriceUpdater::ownSource(const MyMoneyPriceEntries& entries, const QString& officialSource)
{
    for (auto it = entries.cend(); it != entries.cbegin();) {
        --it;
        const auto source = it.value().source();
        if (officialSource.isEmpty() || source != officialSource) {
            // a fixed rate or a price entered by hand does not say which source to ask
            return (source == builtInPriceSource || isUserSource(source)) ? QString(currencyPriceSource) : source;
        }
    }
    return currencyPriceSource;
}

QString OnlinePriceUpdater::ownSourceOf(const MyMoneySecurityPair& pair, const MyMoneyPrice& latest) const
{
    if (!latest.isValid()) {
        return currencyPriceSource;
    }
    if (m_officialSource.isEmpty() || latest.source() != m_officialSource) {
        // a price entered by hand has no source the updater could ask
        return isUserSource(latest.source()) ? QString(currencyPriceSource) : latest.source();
    }
    return ownSource(MyMoneyFile::instance()->priceList().value(pair), m_officialSource);
}

QDate OnlinePriceUpdater::lastOfficialUpdateDate() const
{
    return QDate::fromString(MyMoneyFile::instance()->value(lastOfficialUpdateKey), Qt::ISODate);
}

QDate OnlinePriceUpdater::lastUpdateDate() const
{
    return QDate::fromString(MyMoneyFile::instance()->value(lastUpdateKey), Qt::ISODate);
}

QList<OnlinePriceUpdater::Request> OnlinePriceUpdater::collectRequests() const
{
    QList<Request> requests;
    QSet<QString> requestedIds;

    const auto file = MyMoneyFile::instance();
    const auto baseCurrencyId = file->baseCurrency().id();

    // currencies of open accounts and securities held in open investment accounts
    QSet<QString> currenciesInUse;
    QSet<QString> securitiesInUse;
    QList<MyMoneyAccount> accounts;
    file->accountList(accounts);
    for (const auto& account : std::as_const(accounts)) {
        if (account.isClosed()) {
            continue;
        }
        currenciesInUse.insert(account.currencyId());
        if (account.isInvest()) {
            securitiesInUse.insert(account.currencyId());
            try {
                currenciesInUse.insert(file->security(account.currencyId()).tradingCurrency());
            } catch (const MyMoneyException&) {
            }
        }
    }

    const MyMoneyPriceList priceList = file->priceList();

    const auto preferredPairs = file->preferredPricePairs();

    auto addCurrencyConversion = [&](MyMoneySecurityPair pair) {
        // only the preferred direction of a pair is maintained
        if (preferredPairs.contains(MyMoneySecurityPair(pair.second, pair.first))) {
            pair = MyMoneySecurityPair(pair.second, pair.first);
        }
        const auto id = QStringLiteral("%1 %2").arg(pair.first, pair.second);
        const auto reverseId = QStringLiteral("%1 %2").arg(pair.second, pair.first);
        // one direction of a currency pair is enough
        if (requestedIds.contains(id) || requestedIds.contains(reverseId)) {
            return;
        }

        // prices that were imported, are built in or belong to a "Do not update" source are left alone
        const MyMoneyPrice stored = latestStoredPrice(priceList, pair);
        if (!isUpdatable(stored)) {
            return;
        }

        // the opposite direction is maintained by other means, so leave this one alone as well
        const MyMoneyPrice reverseStored = latestStoredPrice(priceList, MyMoneySecurityPair(pair.second, pair.first));
        if (!isUpdatable(reverseStored)) {
            return;
        }

        // without a preference, use the direction from the foreign currency to the base currency
        if (reverseStored.isValid() && pair.first == baseCurrencyId && !preferredPairs.contains(pair)) {
            return;
        }

        // only keep the exchange rates of currencies that are still in use
        if (pair.first == baseCurrencyId || pair.second == baseCurrencyId) {
            if (!currenciesInUse.contains(file->foreignCurrency(pair.first, pair.second))) {
                return;
            }
        }

        const auto source = ownSourceOf(pair, stored);
        requestedIds.insert(id);
        requests.append({id, QStringLiteral("%1 > %2").arg(pair.first, pair.second), QStringLiteral("%1 > %2").arg(pair.first, pair.second), source});
    };

    // exchange rates that have been downloaded before
    for (auto it = priceList.cbegin(); it != priceList.cend(); ++it) {
        const MyMoneySecurityPair& pair = it.key();
        try {
            if (pair.first.trimmed().isEmpty() || pair.second.trimmed().isEmpty()) {
                continue;
            }
            if (!file->security(pair.first).isCurrency() || !file->security(pair.second).isCurrency()) {
                continue;
            }
            const MyMoneyPriceEntries& entries = it.value();
            if (entries.count() > 0 && entries.begin().key() <= QDate::currentDate()) {
                addCurrencyConversion(pair);
            }
        } catch (const MyMoneyException& e) {
            qDebug() << "Problem with price entry" << pair << e.what();
        }
    }

    // securities with an online source
    const auto securities = file->securityList();
    for (const auto& security : securities) {
        const auto onlineSource = security.value(QStringLiteral("kmm-online-source"));
        if (security.isCurrency() || onlineSource.isEmpty() || isDoNotUpdateSource(onlineSource) || !securitiesInUse.contains(security.id())) {
            continue;
        }

        const auto quoteSystem = security.value(QStringLiteral("kmm-online-quote-system"));
        AlkOnlineQuoteSource alkOnlineSource(onlineSource, quoteProfile(quoteSystem));
        QString symbol;
        switch (alkOnlineSource.idSelector()) {
        case AlkOnlineQuoteSource::IdentificationNumber:
            symbol = security.value(QStringLiteral("kmm-security-id"));
            break;
        case AlkOnlineQuoteSource::Name:
            symbol = security.name();
            break;
        default:
            symbol = security.tradingSymbol();
            break;
        }
        if (symbol.isEmpty()) {
            continue;
        }

        const auto source = (quoteSystem == financeQuoteName) ? QStringLiteral("%1 %2").arg(financeQuoteName, onlineSource) : onlineSource;
        requests.append({security.id(), symbol, security.name(), source});

        // a security traded in a foreign currency also needs the exchange rate
        const auto tradingCurrencyId = security.tradingCurrency();
        if (!tradingCurrencyId.isEmpty() && tradingCurrencyId != baseCurrencyId) {
            addCurrencyConversion(MyMoneySecurityPair(tradingCurrencyId, baseCurrencyId));
        }
    }

    return requests;
}

MyMoneyPrice OnlinePriceUpdater::priceFromQuote(const QString& kmmId, const QDate& quoteDate, double quote, const QString& source) const
{
    if (quote <= 0.0 || !quoteDate.isValid()) {
        return MyMoneyPrice();
    }

    const auto date = qMin(quoteDate, QDate::currentDate());
    MyMoneyMoney price = MyMoneyMoney::ONE;
    MyMoneySecurity fromCurrency;
    MyMoneySecurity toCurrency;
    int precision = 2;

    try {
        const auto file = MyMoneyFile::instance();
        if (!kmmId.contains(QLatin1Char(' '))) {
            // a security
            fromCurrency = file->security(kmmId);
            const auto factor = fromCurrency.value(QStringLiteral("kmm-online-factor"));
            if (!factor.isEmpty()) {
                price = price * MyMoneyMoney(factor);
            }
            toCurrency = file->security(fromCurrency.tradingCurrency());
            precision = fromCurrency.pricePrecision();
        } else {
            // a pair of currencies, separated by blanks
            static const QRegularExpression splitRegex(QStringLiteral("([0-9a-z\\.]+)[^a-z0-9]+([0-9a-z\\.]+)"), QRegularExpression::CaseInsensitiveOption);
            const auto match = splitRegex.match(kmmId);
            if (!match.hasMatch()) {
                return MyMoneyPrice();
            }
            fromCurrency = file->security(match.captured(1));
            toCurrency = file->security(match.captured(2));
            precision = toCurrency.pricePrecision();
        }
    } catch (const MyMoneyException&) {
        return MyMoneyPrice();
    }

    if (fromCurrency.id().isEmpty() || toCurrency.id().isEmpty()) {
        return MyMoneyPrice();
    }

    price *= MyMoneyMoney(quote, MyMoneyMoney::precToDenom(precision));
    return MyMoneyPrice(fromCurrency.id(), toCurrency.id(), date, price, source);
}

bool OnlinePriceUpdater::isRealMoneyAccount(eMyMoney::Account::Type type)
{
    switch (type) {
    case eMyMoney::Account::Type::Checkings:
    case eMyMoney::Account::Type::Savings:
    case eMyMoney::Account::Type::Cash:
    case eMyMoney::Account::Type::CreditCard:
    case eMyMoney::Account::Type::Loan:
    case eMyMoney::Account::Type::Asset:
    case eMyMoney::Account::Type::Liability:
        return true;
    default:
        return false;
    }
}

MyMoneyPrice
OnlinePriceUpdater::officialPrice(const MyMoneyPriceList& priceList, const QString& from, const QString& to, const QDate& date, const QString& officialSource)
{
    MyMoneyPrice best;
    if (officialSource.isEmpty()) {
        return best;
    }
    for (const auto& pair : {MyMoneySecurityPair(from, to), MyMoneySecurityPair(to, from)}) {
        const auto it = priceList.constFind(pair);
        if (it == priceList.cend()) {
            continue;
        }
        const auto& entries = it.value();
        // the last entry of the day or before, then back to the first one of the official source
        auto entry = entries.upperBound(date);
        while (entry != entries.cbegin()) {
            --entry;
            if (entry.value().source() == officialSource) {
                if (!best.isValid() || entry.value().date() > best.date()) {
                    best = entry.value();
                }
                break;
            }
        }
    }
    return best;
}

void OnlinePriceUpdater::start(Run kind)
{
    if (m_running || (kind == Run::Official && m_officialSource.isEmpty())) {
        return;
    }

    m_run = kind;
    m_replacements.clear();
    m_requests = collectRequests();
    if (kind == Run::Official) {
        // the official source is only asked for exchange rates
        QList<Request> pairs;
        for (auto request : std::as_const(m_requests)) {
            if (request.kmmId.contains(QLatin1Char(' '))) {
                request.source = m_officialSource;
                pairs.append(request);
            }
        }
        m_requests = pairs;
    }
    m_prices.clear();
    m_failed.clear();
    m_current = -1;
    m_running = true;
    m_launchDeferred = false;
    launchNext();
}

void OnlinePriceUpdater::cancel()
{
    m_running = false;
    m_timeout.stop();
    m_settle.stop();
    m_retryStore.stop();
    m_requests.clear();
    m_prices.clear();
}

void OnlinePriceUpdater::launchNext()
{
    if (!m_running) {
        return;
    }
    // if a request was given up while it is still downloading, launching continues once it returns
    if (m_inLaunch) {
        m_launchDeferred = true;
        return;
    }

    ++m_current;
    if (m_current >= m_requests.size()) {
        finish();
        return;
    }

    const auto& request = m_requests.at(m_current);
    m_received.clear();
    m_currentFailed = false;
    m_currentDone = false;

    m_quote.setProfile(profileForSource(request.source));
    const auto today = QDate::currentDate();
    auto from = today.addDays(-dateRangeDays);
    if (m_run == Run::Official) {
        const auto last = lastOfficialUpdateDate();
        if (last.isValid() && last < from) {
            from = qMax(last, today.addDays(-maxOfficialRangeDays));
        }
    }
    m_quote.setDateRange(from, today);

    // The quotes may be delivered while launch() is still running or later,
    // depending on the kind of source.
    m_timeout.start();
    m_inLaunch = true;
    const bool launched = m_quote.launch(request.symbol, request.kmmId, request.source);
    m_inLaunch = false;

    if (m_launchDeferred) {
        m_launchDeferred = false;
        QMetaObject::invokeMethod(this, &OnlinePriceUpdater::launchNext, Qt::QueuedConnection);
        return;
    }
    if (m_currentDone || !m_running) {
        return;
    }
    if (!launched || m_currentFailed || !m_received.isEmpty()) {
        finishCurrent();
    }
}

bool OnlinePriceUpdater::isCurrent(const QString& kmmId) const
{
    return m_running && !m_currentDone && m_current >= 0 && m_current < m_requests.size() && m_requests.at(m_current).kmmId == kmmId;
}

void OnlinePriceUpdater::slotQuote(const QString& kmmId, const QString& symbol, const QDate& date, double price)
{
    Q_UNUSED(symbol)
    if (!isCurrent(kmmId)) {
        return;
    }

    const auto received = priceFromQuote(kmmId, date, price, m_requests.at(m_current).source);
    if (!received.isValid()) {
        return;
    }
    // keep one price per date, a later quote for the same date replaces the earlier one
    auto sameDate = std::find_if(m_received.begin(), m_received.end(), [&](const MyMoneyPrice& candidate) {
        return candidate.date() == received.date();
    });
    if (sameDate != m_received.end()) {
        *sameDate = received;
    } else {
        m_received.append(received);
    }

    // inside launch() the request is completed when launch() returns,
    // otherwise wait a moment for further quotes
    if (!m_inLaunch) {
        m_settle.start();
    }
}

void OnlinePriceUpdater::slotFailed(const QString& kmmId, const QString& symbol)
{
    Q_UNUSED(symbol)
    if (!isCurrent(kmmId)) {
        return;
    }
    m_currentFailed = true;
    if (!m_inLaunch && m_received.isEmpty()) {
        finishCurrent();
    }
}

void OnlinePriceUpdater::slotRequestComplete()
{
    finishCurrent();
}

void OnlinePriceUpdater::finishCurrent()
{
    if (!m_running || m_currentDone || m_current < 0 || m_current >= m_requests.size()) {
        return;
    }
    m_currentDone = true;
    m_timeout.stop();
    m_settle.stop();

    if (!m_received.isEmpty()) {
        m_prices.append(m_received);
    } else {
        m_failed.append(m_requests.at(m_current).name);
    }

    QMetaObject::invokeMethod(this, &OnlinePriceUpdater::launchNext, Qt::QueuedConnection);
}

void OnlinePriceUpdater::finish()
{
    // the official source does not need to cover every pair, only a run without any rate has failed
    if (m_run == Run::Official && !m_prices.isEmpty()) {
        m_failed.clear();
    }
    m_storeAttempts = 0;
    tryStore();
}

void OnlinePriceUpdater::tryStore()
{
    if (!m_running) {
        return;
    }

    int stored = 0;
    if (!storePrices(stored)) {
        // the file may be busy with a transaction of the user, try again a little later
        if (++m_storeAttempts < maxStoreAttempts) {
            m_retryStore.start();
            return;
        }
        m_running = false;
        Q_EMIT finished(0, m_failed, true);
        return;
    }

    m_running = false;
    Q_EMIT finished(stored, m_failed, false);
}

bool OnlinePriceUpdater::storePrices(int& stored)
{
    stored = 0;
    if (m_prices.isEmpty()) {
        return true;
    }

    const auto file = MyMoneyFile::instance();
    if (file->hasTransaction()) {
        return false;
    }

    try {
        MyMoneyFileTransaction ft;

        // add the missing days, an existing price is only replaced by the official rate
        QList<MyMoneyPrice> toStore;
        QList<MyMoneyPrice> toRemove;
        QStringList replaced;
        for (const auto& price : std::as_const(m_prices)) {
            const MyMoneyPrice existing = file->price(price.from(), price.to(), price.date(), true);
            if (existing.isValid()) {
                if (m_run != Run::Official || !officialReplaces(existing.source(), m_officialSource, isOnlineSource(existing.source()))) {
                    continue;
                }
                // the stored rate may be the one for the opposite direction
                if (existing.from() != price.from()) {
                    toRemove.append(existing);
                }
                replaced.append(QStringLiteral("%1 > %2 %3: %4 (%5) -> %6 (%7)")
                                    .arg(price.from(),
                                         price.to(),
                                         price.date().toString(Qt::ISODate),
                                         existing.rate(price.to()).toString(),
                                         existing.source(),
                                         price.rate(price.to()).toString(),
                                         price.source()));
            }
            toStore.append(price);
        }

        for (const auto& price : std::as_const(toRemove)) {
            file->removePrice(price);
        }

        for (int i = 0; i < toStore.size(); ++i) {
            // emit the file's signals for the last price only
            file->blockSignals(i < toStore.size() - 1);
            file->addPrice(toStore.at(i));
            ++stored;
        }

        // remember in the file that this was done today
        if (stored > 0) {
            file->setValue(m_run == Run::Official ? lastOfficialUpdateKey : lastUpdateKey, QDate::currentDate().toString(Qt::ISODate));
        }
        ft.commit();
        m_replacements = replaced;
    } catch (const MyMoneyException&) {
        file->blockSignals(false);
        qDebug() << "Unable to add downloaded prices to storage";
        stored = 0;
        return false;
    }
    return true;
}
