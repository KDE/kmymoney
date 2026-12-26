/*
    SPDX-FileCopyrightText: 2026 Roger Collin
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "financialdashboard.h"
#include "kmymoneyutils.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QAbstractItemModel>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QDate>
#include <QElapsedTimer>
#include <QEvent>
#include <QDebug>
#include <QLoggingCategory>
#include <QHash>
#include <QFile>
#include <QFont>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStringList>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextOption>
#include <QTextTable>
#include <QTimer>
#include <QUndoStack>

#include <KCoreConfigSkeleton>
#include <KLocalizedString>
#include <KPluginFactory>

#include "accountsmodel.h"
#include "icons.h"
#include "journalmodel.h"
#include "kmymoneysettings.h"
#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneymoney.h"
#include "mymoneypayee.h"
#include "mymoneyprice.h"
#include "mymoneysecurity.h"
#include "mymoneysplit.h"
#include "mymoneytransaction.h"
#include "mymoneytransactionfilter.h"
#include "mymoneyutils.h"
#include "parametersmodel.h"
#include "pricemodel.h"
#include "securitiesmodel.h"
#include "plugins/views/reports/reportsviewenums.h"

using namespace Icons;
using namespace eMyMoney;

namespace {

Q_LOGGING_CATEGORY(lcFinancialDashboard, "kmymoney.financialdashboard", QtWarningMsg)

const QString ViewLedger = QStringLiteral("ledger");

// Observe storage models as well as the engine's commit notifications. Model
// resets cover file unload/reload, and the undo stack covers direct undo/redo.
QList<QAbstractItemModel*> dashboardFinancialModels(MyMoneyFile* file)
{
    return {file->accountsModel(), file->journalModel(), file->priceModel(),
            file->securitiesModel(), file->currenciesModel(), file->parametersModel(),
            file->fileInfoModel()};
}

QString pixmapToDataUri(const QPixmap& pixmap)
{
    QImage image(pixmap.toImage());
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (buffer.open(QIODevice::WriteOnly)) {
        image.save(&buffer, "PNG");
        return QLatin1String("data:image/png;base64,") + QString(bytes.toBase64());
    }
    return {};
}

bool accountNameLess(const MyMoneyAccount& left, const MyMoneyAccount& right)
{
    return left.name().localeAwareCompare(right.name()) < 0;
}

QString showColoredAmount(const QString& amount, bool isNegative)
{
    if (isNegative) {
        return QStringLiteral("<font color=\"%1\">%2</font>")
            .arg(KMyMoneySettings::schemeColor(SchemeColor::Negative).name(), amount);
    }
    return amount;
}

QString link(const QString& view, const QString& query, const QString& title = {})
{
    QString titlePart;
    auto escapedTitle = title.toHtmlEscaped();
    if (!escapedTitle.isEmpty()) {
        titlePart = QStringLiteral(" title=\"%1\"")
                        .arg(escapedTitle.replace(QLatin1Char(' '), QStringLiteral("&nbsp;")));
    }
    return QStringLiteral("<a href=\"/%1%2\"%3>").arg(view, query, titlePart);
}

QString linkend()
{
    return QStringLiteral("</a>");
}

// Resource contents are immutable for the lifetime of this plugin. Cache only
// successful reads so a missing resource still uses the caller's fallback.
QString dashboardResource(const QString& fileName, const QString& fallback = {})
{
    static QHash<QString, QString> resources;
    const auto it = resources.constFind(fileName);
    if (it != resources.cend())
        return it.value();
    QFile file(QStringLiteral(":/financialdashboard/html/") + fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return fallback;
    const auto contents = QString::fromUtf8(file.readAll());
    resources.insert(fileName, contents);
    return contents;
}

QString loadDashboardPanel(const QString& fileName,
                           const QMap<QString, QString>& values,
                           const QString& fallbackHtml)
{
    auto html = dashboardResource(fileName, fallbackHtml);
    if (fileName == QStringLiteral("assets-scroll-list.html")
        || fileName == QStringLiteral("assets-scroll-totals.html")) {
        static const QRegularExpression optionalLiabilities(
            QStringLiteral(R"(<!-- liabilities-begin -->[\s\S]*?<!-- liabilities-end -->)"));
        if (values.value(QStringLiteral("liabilitiesRows")).isEmpty())
            html.remove(optionalLiabilities);
    }

    // Expand only tokens in the template, never tokens in inserted account
    // names, rendered panels or other user data.
    static const QRegularExpression token(
        QStringLiteral(R"(\{\{(?:scale:([A-Za-z0-9_]+):(\d+)|([A-Za-z0-9_]+))\}\})"));
    QString result;
    result.reserve(html.size());
    qsizetype offset = 0;
    auto matches = token.globalMatch(html);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += html.mid(offset, match.capturedStart() - offset);
        if (match.capturedStart(1) >= 0) {
            bool ok = false;
            const double percent = values.value(match.captured(1)).toDouble(&ok);
            const int maximum = match.captured(2).toInt();
            result += QString::number(ok ? qMax(1, qRound(qBound(0.0, percent, 100.0) / 100.0 * maximum)) : 0);
        } else {
            result += values.value(match.captured(3), match.captured());
        }
        offset = match.capturedEnd();
    }
    result += html.mid(offset);
    return result;
}

// Keep measurement and preview documents consistent with the live panel.
void prepareDashboardDocument(QTextDocument& document, const QFont& font,
                              const QString& html, int width)
{
    document.setDefaultFont(font);
    document.setDefaultStyleSheet(KMyMoneyUtils::getStylesheet());
    document.setDocumentMargin(0);
    document.setHtml(html);
    document.setTextWidth(width);
}

// Parse immutable chart settings once; the palette fallback remains dynamic.
struct DashboardChartSettings {
    int chartWidth = 760;
    int chartHeight = 300;
    int chartLeftMargin = 110;
    int chartRightMargin = 30;
    int chartTopMargin = 18;
    int chartBottomMargin = 52;
    int chartAxisFontDelta = 2;
    int chartLineWidth = 3;
    int chartYearInterval = 2;
    int chartGridLines = 4;
    bool chartShowGrid = true;
    QColor chartAxisColor;
};

const DashboardChartSettings& dashboardChartSettings()
{
    static const auto settings = [] {
        DashboardChartSettings config;
        QFile chartConfig(QStringLiteral(":/financialdashboard/html/networth-chart.conf"));
        if (chartConfig.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!chartConfig.atEnd()) {
                const QString line = QString::fromUtf8(chartConfig.readLine()).trimmed();
                if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                    continue;
                const int equals = line.indexOf(QLatin1Char('='));
                if (equals <= 0)
                    continue;
                const QString key = line.left(equals).trimmed();
                const QString value = line.mid(equals + 1).trimmed();
                bool ok = false;
                const int intValue = value.toInt(&ok);

                if (key == QStringLiteral("width") && ok)
                    config.chartWidth = qMax(320, intValue);
                else if (key == QStringLiteral("height") && ok)
                    config.chartHeight = qMax(180, intValue);
                else if (key == QStringLiteral("leftMargin") && ok)
                    config.chartLeftMargin = qMax(50, intValue);
                else if (key == QStringLiteral("rightMargin") && ok)
                    config.chartRightMargin = qMax(10, intValue);
                else if (key == QStringLiteral("topMargin") && ok)
                    config.chartTopMargin = qMax(5, intValue);
                else if (key == QStringLiteral("bottomMargin") && ok)
                    config.chartBottomMargin = qMax(25, intValue);
                else if (key == QStringLiteral("axisFontDelta") && ok)
                    config.chartAxisFontDelta = qBound(-2, intValue, 8);
                else if (key == QStringLiteral("lineWidth") && ok)
                    config.chartLineWidth = qBound(1, intValue, 10);
                else if (key == QStringLiteral("yearInterval") && ok)
                    config.chartYearInterval = qMax(1, intValue);
                else if (key == QStringLiteral("gridLines") && ok)
                    config.chartGridLines = qBound(1, intValue, 10);
                else if (key == QStringLiteral("showGrid"))
                    config.chartShowGrid =
                        !(value.compare(QStringLiteral("false"), Qt::CaseInsensitive) == 0
                          || value == QStringLiteral("0")
                          || value.compare(QStringLiteral("no"), Qt::CaseInsensitive) == 0);
                else if (key == QStringLiteral("axisColor")) {
                    const QColor requestedColor(value);
                    if (requestedColor.isValid())
                        config.chartAxisColor = requestedColor;
                }
            }
        }
        return config;
    }();
    return settings;
}

struct DashboardWithdrawal {
    QString label;
    QString date;
    QString accountId;
    QString transactionId;
    MyMoneyMoney amount;
};

struct WithdrawalResult {
    QList<DashboardWithdrawal> items;
    qsizetype transactionCount = 0;
    int unvaluedTransactions = 0;
};

WithdrawalResult collectWithdrawals(MyMoneyFile* file, const MyMoneySecurity& baseCurrency,
                                    const QDate& today, QHash<QString, MyMoneyAccount>& accountById)
{
    const QDate withdrawalStart = today.addDays(-29);
    WithdrawalResult result;
    auto& dashboardWithdrawals = result.items;
    QHash<QString, QMap<QDate, MyMoneyMoney>> fxRates;
    auto rateAtDate = [&](const QString& from, const QString& to, const QDate& date) {
        if (from == to)
            return MyMoneyMoney(1, 1);
        auto& dates = fxRates[from + QLatin1Char('/') + to];
        auto it = dates.constFind(date);
        if (it != dates.cend())
            return it.value();
        MyMoneyMoney rate;
        try {
            const auto price = file->price(from, to, date);
            // An invalid MyMoneyPrice returns 1 from rate(); never use that fallback.
            if (price.isValid() && price.rate().isPositive())
                rate = price.rate(to);
        } catch (const MyMoneyException&) {
            // Leave the rate invalid if the price cannot be used.
        }
        dates.insert(date, rate);
        return rate;
    };
    auto convertWithdrawalAmount = [&](MyMoneyMoney& value, const MyMoneyAccount& account, const QDate& date) {
        if (value.isZero() || account.currencyId() == baseCurrency.id())
            return true;
        const auto rate = rateAtDate(account.tradingCurrencyId(), baseCurrency.id(), date);
        if (!rate.isPositive())
            return false;
        value = (value * rate).convert(10000);
        return true;
    };
    MyMoneyTransactionFilter filter;
    filter.setReportAllSplits(false);
    filter.setDateFilter(withdrawalStart, today);
    QList<MyMoneyTransaction> transactions;
    file->transactionList(transactions, filter);
    result.transactionCount = transactions.size();
    for (const auto& transaction : std::as_const(transactions)) {
        const auto date = transaction.postDate();
        if (date < withdrawalStart || date > today)
            continue;
        MyMoneyMoney expenseTotal;
        MyMoneyMoney fundingTotal;
        QString sourceAccountId, payeeId, memo;
        bool hasInvestmentSplit = false;
        bool hasExpenseSplit = false;
        bool missingWithdrawalRate = false;
        const auto splits = transaction.splits();
        for (const auto& split : splits) {
            const auto id = split.accountId();
            if (!accountById.contains(id))
                accountById.insert(id, file->account(id));
            const auto& account = accountById[id];
            const auto type = account.accountType();
            if (type == Account::Type::Expense && !split.shares().isZero()) {
                hasExpenseSplit = true;
                auto value = split.shares() * MyMoneyMoney::MINUS_ONE;
                if (convertWithdrawalAmount(value, account, date))
                    expenseTotal += value;
                else
                    missingWithdrawalRate = true;
            }
            if (type == Account::Type::Investment || type == Account::Type::Stock)
                hasInvestmentSplit = true;
            switch (type) {
            case Account::Type::Checkings:
            case Account::Type::Savings:
            case Account::Type::Cash:
            case Account::Type::Asset:
            case Account::Type::AssetLoan:
            case Account::Type::CreditCard:
            case Account::Type::Liability:
            case Account::Type::Loan: {
                auto funding = split.shares();
                if (!convertWithdrawalAmount(funding, account, date)) {
                    missingWithdrawalRate = true;
                    break;
                }
                fundingTotal += funding;
                if (sourceAccountId.isEmpty() && funding.isNegative()) {
                    sourceAccountId = id;
                    payeeId = split.payeeId();
                    memo = split.memo();
                }
                break;
            }
            default:
                break;
            }
        }
        if (missingWithdrawalRate) {
            // Do not rank a partially valued transaction as a withdrawal.
            if (hasExpenseSplit && !hasInvestmentSplit)
                ++result.unvaluedTransactions;
            continue;
        }
        if (!hasInvestmentSplit && expenseTotal.isNegative()
            && fundingTotal.isNegative() && !sourceAccountId.isEmpty()) {
            QString label;
            if (!payeeId.isEmpty()) {
                try {
                    label = file->payee(payeeId).name();
                } catch (const MyMoneyException&) {
                }
            }
            if (label.isEmpty())
                label = memo.isEmpty() ? i18n("Withdrawal") : memo;
            dashboardWithdrawals.append({label.toHtmlEscaped(), MyMoneyUtils::formatDate(date).toHtmlEscaped(),
                                         sourceAccountId, transaction.id(), expenseTotal * MyMoneyMoney::MINUS_ONE});
        }
    }
    return result;
}

const QStringList& dashboardBarColors()
{
    static const QStringList colors{
        QStringLiteral("#4f8fca"),
        QStringLiteral("#79addd"),
        QStringLiteral("#73b968"),
        QStringLiteral("#f0ad3b"),
        QStringLiteral("#7d61bd"),
        QStringLiteral("#4aa9a6"),
        QStringLiteral("#e8758d"),
        QStringLiteral("#d96464"),
        QStringLiteral("#969696"),
        QStringLiteral("#9d7acb"),
    };
    return colors;
}

QString dashboardMoneyText(const MyMoneyMoney& amount, const MyMoneySecurity& currency, int precision)
{
    return amount.formatMoney(currency.tradingSymbol(), precision).replace(QChar(' '), "&nbsp;");
}

QString renderWithdrawalRows(const QList<DashboardWithdrawal>& withdrawals, const MyMoneySecurity& baseCurrency, int precision)
{
    const auto& colors = dashboardBarColors();
    const double largest = withdrawals.isEmpty() ? 0.0 : withdrawals.first().amount.toDouble();
    QString rows;
    for (int i = 0; i < colors.size(); ++i) {
        QMap<QString, QString> values;
        values.insert(QStringLiteral("withdrawalColor"), colors.at(i));
        if (i < withdrawals.size()) {
            const auto& item = withdrawals.at(i);
            values.insert(QStringLiteral("withdrawalLinkStart"),
                          link(ViewLedger, QStringLiteral("?id=%1&amp;transaction=%2").arg(item.accountId, item.transactionId)));
            values.insert(QStringLiteral("withdrawalLinkEnd"), linkend());
            values.insert(QStringLiteral("withdrawalLabel"), item.label);
            values.insert(QStringLiteral("withdrawalDate"), item.date);
            values.insert(QStringLiteral("withdrawalAmount"),
                          dashboardMoneyText(item.amount, baseCurrency, precision));
            const int width = largest <= 0.0 ? 0 : qMax(2, qRound(item.amount.toDouble() / largest * 100.0));
            values.insert(QStringLiteral("withdrawalWidth"), QString::number(width));
        } else {
            for (const auto& key : {"withdrawalLinkStart", "withdrawalLinkEnd", "withdrawalLabel", "withdrawalDate", "withdrawalAmount"})
                values.insert(QString::fromLatin1(key), QString());
            values.insert(QStringLiteral("withdrawalWidth"), QStringLiteral("0"));
        }
        if (i > 0)
            rows += QLatin1Char('\n');
        rows += loadDashboardPanel(QStringLiteral("withdrawal-row.html"), values, QString());
    }
    return rows;
}

QString renderNetWorthChart(const QList<MyMoneyMoney>& netWorthHistory, const MyMoneySecurity& baseCurrency,
                            const QDate& today)
{
    const QDate historyStart = today.addYears(-10);
    double historyMin = 0.0;
    double historyMax = 0.0;
    if (!netWorthHistory.isEmpty()) {
        historyMin = historyMax = netWorthHistory.first().toDouble();
        for (const auto& value : std::as_const(netWorthHistory)) {
            historyMin = qMin(historyMin, value.toDouble());
            historyMax = qMax(historyMax, value.toDouble());
        }
    }
    if (qFuzzyCompare(historyMin + 1.0, historyMax + 1.0)) {
        historyMin -= 1.0;
        historyMax += 1.0;
    }

    const auto& chart = dashboardChartSettings();
    const auto chartAxisColor = chart.chartAxisColor.isValid()
        ? chart.chartAxisColor : QApplication::palette().color(QPalette::Text);

    QPixmap netWorthPixmap(chart.chartWidth, chart.chartHeight);
    netWorthPixmap.fill(Qt::transparent);
    {
        QPainter painter(&netWorthPixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const auto palette = QApplication::palette();
        const QRectF plot(chart.chartLeftMargin,
                          chart.chartTopMargin,
                          qMax(50, chart.chartWidth - chart.chartLeftMargin - chart.chartRightMargin),
                          qMax(50, chart.chartHeight - chart.chartTopMargin - chart.chartBottomMargin));

        QFont axisFont = painter.font();
        axisFont.setPointSize(qMax(6, axisFont.pointSize() + chart.chartAxisFontDelta));
        painter.setFont(axisFont);

        QPen axisPen(chartAxisColor);
        axisPen.setWidth(1);

        QPen gridPen(palette.color(QPalette::Mid));
        gridPen.setWidth(1);

        // Horizontal grid lines and dollar-value labels.
        for (int i = 0; i <= chart.chartGridLines; ++i) {
            const qreal y = plot.top() + plot.height() * i / chart.chartGridLines;
            if (chart.chartShowGrid) {
                painter.setPen(gridPen);
                painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            }

            const double tickValue =
                historyMax - (historyMax - historyMin) * i / chart.chartGridLines;
            const QString tickLabel =
                MyMoneyMoney(tickValue)
                    .formatMoney(baseCurrency.tradingSymbol(), 0);
            painter.setPen(axisPen);
            painter.drawText(QRectF(0.0, y - 10.0, 96.0, 20.0),
                             Qt::AlignRight | Qt::AlignVCenter,
                             tickLabel);
        }

        // Vertical axis.
        painter.setPen(axisPen);
        painter.drawLine(QPointF(plot.left(), plot.top()),
                         QPointF(plot.left(), plot.bottom()));

        // Year ticks along the horizontal axis.
        const int startYear = historyStart.year();
        const int endYear = today.year();
        painter.setPen(axisPen);
        for (int year = startYear; year <= endYear; year += chart.chartYearInterval) {
            const int monthsFromStart =
                (year - startYear) * 12;
            const qreal x =
                plot.left()
                + plot.width()
                    * qMin(monthsFromStart,
                           netWorthHistory.size() - 1)
                    / qMax(1, netWorthHistory.size() - 1);
            painter.drawLine(QPointF(x, plot.bottom()),
                             QPointF(x, plot.bottom() + 4.0));
            painter.drawText(QRectF(x - 28.0,
                                    plot.bottom() + 6.0,
                                    56.0,
                                    20.0),
                             Qt::AlignHCenter | Qt::AlignTop,
                             QString::number(year));
        }
        if ((endYear - startYear) % chart.chartYearInterval != 0) {
            painter.drawText(QRectF(plot.right() - 28.0,
                                    plot.bottom() + 6.0,
                                    56.0,
                                    20.0),
                             Qt::AlignHCenter | Qt::AlignTop,
                             QString::number(endYear));
        }

        QPainterPath path;
        for (int i = 0; i < netWorthHistory.size(); ++i) {
            const double value = netWorthHistory.at(i).toDouble();
            const qreal x =
                plot.left()
                + (netWorthHistory.size() <= 1
                       ? 0.0
                       : plot.width() * i
                             / (netWorthHistory.size() - 1.0));
            const qreal y =
                plot.bottom()
                - plot.height()
                    * (value - historyMin)
                    / (historyMax - historyMin);
            if (i == 0)
                path.moveTo(x, y);
            else
                path.lineTo(x, y);
        }
        QPen linePen(palette.color(QPalette::Highlight));
        linePen.setWidth(chart.chartLineWidth);
        painter.setPen(linePen);
        painter.drawPath(path);
    }
    return pixmapToDataUri(netWorthPixmap);
}

QTextBrowser* findDashboardHost()
{
    // Plugin-only Home host discovery. Never attach to an unrelated
    // text browser; keep the static panel if the Home host is ambiguous.
    QTextBrowser* host = nullptr;
    for (auto* widget : QApplication::allWidgets()) {
        auto* browser = qobject_cast<QTextBrowser*>(widget);
        if (!browser
            || !browser->parentWidget() || !browser->parentWidget()->inherits("KHomeView"))
            continue;
        if (host) {
            host = nullptr;
            break;
        }
        host = browser;
    }
    return host;
}

} // namespace

// QTextBrowser supports rich-text tables, but not nested CSS scroll regions.
// Place a native account-list browser over an image in the Home document.
// The image provides the document layout and a static preview when printed.
class DashboardAccountScroll : public QObject
{
public:
    DashboardAccountScroll(QTextBrowser* host, QObject* owner, bool accountPanel = true)
        : QObject(owner)
        , m_host(host)
        , m_list(new QTextBrowser(host->viewport()))
        , m_accountPanel(accountPanel)
    {
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setOpenLinks(false);
        m_list->setOpenExternalLinks(false);
        m_list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        m_list->setAccessibleName(m_accountPanel ? i18n("Asset and liability accounts") : i18n("Income and expense categories"));
        m_list->hide();
        connect(m_list, &QTextBrowser::anchorClicked, host, &QTextBrowser::anchorClicked);
        connect(host->document(), &QTextDocument::contentsChanged, this, [this] {
            m_markerPosition = -1;
            schedulePosition();
        });
        connect(host->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                this, [this] { schedulePosition(); });
        connect(host->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { schedulePosition(); });
        connect(host->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { schedulePosition(); });
        host->viewport()->installEventFilter(this);
        m_list->viewport()->installEventFilter(this);
        connect(m_list->verticalScrollBar(), &QScrollBar::rangeChanged,
                this, [this] { schedulePosition(); });
    }

    ~DashboardAccountScroll() override
    {
        delete m_list.data();
    }

    bool matches(QTextBrowser* host) const
    {
        return m_host && m_host == host;
    }

    QString setContent(const QString& html, int width, int height, QTextDocument* preparedPreview = nullptr)
    {
        if (!m_host || !m_list)
            return {};
        const int scroll = m_list->verticalScrollBar()->value();
        m_list->hide();
        m_list->setFont(m_host->font());
        m_list->document()->setDefaultStyleSheet(KMyMoneyUtils::getStylesheet());
        m_list->document()->setDocumentMargin(0);
        m_list->setHtml(html);
        m_list->resize(width, height);
        m_restoreScroll = scroll;

        // Render a first-page preview so printing or a delayed overlay does not
        // leave a blank account panel. The live widget supplies the full list.
        QTextDocument preview;
        if (!preparedPreview) {
            prepareDashboardDocument(preview, m_host->font(), html, width);
            preparedPreview = &preview;
        }
        QPixmap pixmap(width, height);
        pixmap.fill(QApplication::palette().color(QPalette::Base));
        QPainter painter(&pixmap);
        preparedPreview->drawContents(&painter, QRectF(0, 0, width, height));
        painter.end();
        m_markerPosition = -1;
        m_marker = pixmapToDataUri(pixmap);
        m_size = QSize(width, height);
        schedulePosition();
        return QStringLiteral("<p style=\"margin:0;\"><img src=\"%1\" width=\"%2\" height=\"%3\" alt=\"%4\"></p>")
            .arg(m_marker).arg(width).arg(height).arg(m_list->accessibleName().toHtmlEscaped());
    }

    void clear()
    {
        m_markerPosition = -1;
        m_marker.clear();
        m_restoreScroll = -1;
        if (m_list)
            m_list->hide();
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (m_host && object == m_host->viewport()
            && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
            schedulePosition();
        if (m_list && object == m_list->viewport()
            && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
            schedulePosition();
        return QObject::eventFilter(object, event);
    }

private:
    // The fixed totals table is the first nested table following the image
    // in the same dashboard cell. Match its shape before changing its format.
    void alignTotals(const QTextCursor& marker)
    {
        auto* parent = marker.currentTable();
        if (!parent || !m_list)
            return;
        const auto markerCell = parent->cellAt(marker);
        if (!markerCell.isValid())
            return;
        for (auto* frame : parent->childFrames()) {
            auto* table = qobject_cast<QTextTable*>(frame);
            if (!table || table->firstPosition() <= marker.position()
                || table->firstPosition() > markerCell.lastCursorPosition().position())
                continue;
            if ((table->rows() != 4 && table->rows() != 3) || table->columns() != 2
                || table->cellAt(0, 0).columnSpan() != 2)
                return;
            // Use the space actually consumed by the scrollbar, not the
            // style's nominal extent (overlay scrollbars may consume none).
            const int inset = qMax(0, m_list->width() - m_list->viewport()->width());
            auto format = table->format();
            if (qAbs(format.rightMargin() - inset) > 0.5) {
                format.setRightMargin(inset);
                table->setFormat(format);
            }
            return;
        }
    }

    void schedulePosition()
    {
        if (m_pending)
            return;
        m_pending = true;
        QTimer::singleShot(0, this, [this] {
            m_pending = false;
            positionList();
        });
    }

    int markerPosition(QTextDocument* document)
    {
        if (m_markerPosition >= 0 && m_markerDocument == document
            && m_markerRevision == document->revision())
            return m_markerPosition;
        m_markerDocument = document;
        m_markerRevision = document->revision();
        m_markerPosition = -1;
        for (auto block = document->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto fragment = it.fragment();
                if (fragment.isValid() && fragment.charFormat().isImageFormat()
                    && fragment.charFormat().toImageFormat().name() == m_marker) {
                    m_markerPosition = fragment.position();
                    return m_markerPosition;
                }
            }
        }
        return -1;
    }

    void positionList()
    {
        if (!m_host || !m_list || m_marker.isEmpty())
            return;
        auto* document = m_host->document();
        const int position = markerPosition(document);
        if (position < 0) {
            // Home content was replaced (plugin disabled, file closed, etc.).
            m_list->hide();
            return;
        }
        QTextCursor cursor(document);
        cursor.setPosition(position);
        const auto origin = m_host->cursorRect(cursor);
        const auto bounds = document->documentLayout()->blockBoundingRect(cursor.block());
        const int width = qMax(m_size.width(), static_cast<int>(std::floor(bounds.width())));
        const QRect geometry(origin.topLeft(), QSize(width, m_size.height()));
        if (!geometry.intersects(m_host->viewport()->rect())) {
            m_list->hide();
            return;
        }
        m_list->setGeometry(geometry);
        m_list->show();
        m_list->raise();
        if (m_accountPanel)
            alignTotals(cursor);
        if (m_restoreScroll >= 0) {
            m_list->verticalScrollBar()->setValue(m_restoreScroll);
            m_restoreScroll = -1;
        }
    }

    QPointer<QTextBrowser> m_host;
    QPointer<QTextBrowser> m_list;
    QString m_marker;
    QPointer<QTextDocument> m_markerDocument;
    int m_markerPosition = -1;
    int m_markerRevision = -1;
    QSize m_size;
    bool m_accountPanel = true;
    bool m_pending = false;
    int m_restoreScroll = -1;
};

FinancialDashboard::FinancialDashboard(QObject* parent,
                                       const KPluginMetaData& metaData,
                                       const QVariantList& args)
    : KMyMoneyPlugin::Plugin(parent, metaData, args)
{
    Q_INIT_RESOURCE(financialdashboard);

    auto* file = MyMoneyFile::instance();
    connect(file, &MyMoneyFile::dataChanged, this, &FinancialDashboard::invalidateReportCache);
    connect(file, &MyMoneyFile::modelsLoaded, this, &FinancialDashboard::invalidateReportCache);
    connect(file, &MyMoneyFile::modelsReadyToUse, this, &FinancialDashboard::invalidateReportCache);
    connect(file, &MyMoneyFile::storageTransactionStarted, this, &FinancialDashboard::invalidateReportCache);
    connect(file, &MyMoneyFile::storageTransactionEnded, this, &FinancialDashboard::invalidateReportCache);
    connect(file->undoStack(), &QUndoStack::indexChanged, this, &FinancialDashboard::invalidateReportCache);
    connect(KMyMoneySettings::self(), &KCoreConfigSkeleton::configChanged,
            this, &FinancialDashboard::invalidateReportCache);
    for (auto* model : dashboardFinancialModels(file)) {
        connect(model, &QAbstractItemModel::dataChanged, this, &FinancialDashboard::invalidateReportCache);
        connect(model, &QAbstractItemModel::rowsInserted, this, &FinancialDashboard::invalidateReportCache);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &FinancialDashboard::invalidateReportCache);
        connect(model, &QAbstractItemModel::rowsMoved, this, &FinancialDashboard::invalidateReportCache);
        connect(model, &QAbstractItemModel::modelAboutToBeReset, this, &FinancialDashboard::invalidateReportCache);
        connect(model, &QAbstractItemModel::modelReset, this, &FinancialDashboard::invalidateReportCache);
        connect(model, &QAbstractItemModel::layoutChanged, this, &FinancialDashboard::invalidateReportCache);
    }
}

void FinancialDashboard::plug(KXMLGUIFactory* guiFactory)
{
    Q_UNUSED(guiFactory)
}

void FinancialDashboard::unplug()
{
    invalidateReportCache();
    delete m_accountScroll;
    m_accountScroll = nullptr;
    delete m_categoryScroll;
    m_categoryScroll = nullptr;
}

QList<KMyMoneyPlugin::HomePageItem> FinancialDashboard::homePageItems() const
{
    return {{QStringLiteral("overview"),
             i18nc("@title Home page section", "Financial Dashboard")}};
}

QString FinancialDashboard::renderHomePageItem(const QString& itemId,
                                               const QVariantMap& arguments)
{
    if (itemId != QLatin1String("overview"))
        return {};
    return renderDashboard(arguments);
}

void FinancialDashboard::invalidateReportCache()
{
    // A generation counter also prevents saving results if a notification was
    // delivered while the native reports were being constructed.
    ++m_reportCacheGeneration;
    if (!m_cachedNetWorth.isEmpty() || !m_cachedIncomeExpense.isEmpty())
        qCDebug(lcFinancialDashboard) << "Financial dashboard report cache INVALIDATED";
    m_cachedNetWorth.clear();
    m_cachedIncomeExpense.clear();
    m_reportCacheKey.clear();
    m_reportCacheProvider.clear();
}

std::pair<QVariantMap, QVariantMap> FinancialDashboard::nativeReports(const QDate& today, const QString& currencyId)
{
    const auto name = QStringLiteral("reportsview");
    auto* reports = pPlugins.data.value(name, nullptr);
    if (!reports) {
        invalidateReportCache();
        qCDebug(lcFinancialDashboard) << "Financial dashboard report cache BYPASS: Reports plugin unavailable";
        return {};
    }

    // The standard plugin registry owns the QObject behind the DataPlugin
    // interface. Never reuse results from a destroyed/replaced provider.
    QPointer<QObject> provider(pPlugins.standard.value(name, nullptr));
    const auto providerMatches = provider && qobject_cast<KMyMoneyPlugin::DataPlugin*>(provider.data()) == reports;
    if (providerMatches)
        connect(provider.data(), &QObject::destroyed, this, &FinancialDashboard::invalidateReportCache, Qt::UniqueConnection);

    auto* file = MyMoneyFile::instance();
    const QVariantList key{today, currencyId, KMyMoneySettings::expertMode(),
                           KMyMoneySettings::firstFiscalMonth(), KMyMoneySettings::firstFiscalDay(),
                           KMyMoneySettings::showAllAccounts(), KMyMoneySettings::hideZeroBalanceAccountsHome()};
    const auto canCache = [&] {
        if (!providerMatches || !provider || file->hasTransaction() || file->signalsBlocked()
            || qEnvironmentVariableIntValue("KMYMONEY_DASHBOARD_DISABLE_REPORT_CACHE") != 0)
            return false;
        const auto models = dashboardFinancialModels(file);
        return std::none_of(models.cbegin(), models.cend(), [](const QAbstractItemModel* model) {
            return !model || model->signalsBlocked();
        });
    };
    if (canCache() && m_reportCacheProvider == provider && m_reportCacheKey == key
        && !m_cachedNetWorth.isEmpty() && !m_cachedIncomeExpense.isEmpty()) {
        qCDebug(lcFinancialDashboard) << "Financial dashboard report cache HIT";
        return {m_cachedNetWorth, m_cachedIncomeExpense};
    }

    invalidateReportCache();
    const bool cacheable = canCache();
    qCDebug(lcFinancialDashboard) << (cacheable ? "Financial dashboard report cache MISS" : "Financial dashboard report cache BYPASS");
    const auto generation = m_reportCacheGeneration;
    const auto date = today.toString(Qt::ISODate);
    auto netWorth = reports->requestData(date, eWidgetPlugin::WidgetType::NetWorthHistory).toMap();
    if ((providerMatches && !provider) || pPlugins.data.value(name, nullptr) != reports)
        return {};
    auto incomeExpense = reports->requestData(date, eWidgetPlugin::WidgetType::IncomeExpenseHistory).toMap();
    if ((providerMatches && !provider) || pPlugins.data.value(name, nullptr) != reports)
        return {};

    // Do not cache failed/empty requests. Existing report extraction and
    // reconciliation checks still run for both fresh and cached results.
    if (cacheable && canCache() && generation == m_reportCacheGeneration
        && !netWorth.isEmpty() && !incomeExpense.isEmpty()) {
        m_reportCacheKey = key;
        m_reportCacheProvider = provider;
        m_cachedNetWorth = netWorth;
        m_cachedIncomeExpense = incomeExpense;
    } else if (cacheable) {
        qCDebug(lcFinancialDashboard) << "Financial dashboard report cache NOT STORED: failed request or changed data";
    }
    return {netWorth, incomeExpense};
}

QString FinancialDashboard::renderDashboard(const QVariantMap& arguments)
{
    auto file = MyMoneyFile::instance();
    const auto baseCurrency = file->baseCurrency();
    const auto today = QDate::currentDate();
    const int prec = MyMoneyMoney::denomToPrec(baseCurrency.smallestAccountFraction());

    QList<MyMoneyAccount> accounts;
    QList<MyMoneyAccount> assets;
    QList<MyMoneyAccount> liabilities;
    file->accountList(accounts);

    // Use the same existing DataPlugin lookup as the forecast plugin.
    // The Home view does not need to know which reports this plugin uses.
    const auto [nativeNetWorth, nativeIncomeExpense] = nativeReports(today, baseCurrency.id());

    QElapsedTimer timer;
    timer.start();
    QHash<QString, MyMoneyAccount> accountById;
    for (const auto& account : std::as_const(accounts))
        accountById.insert(account.id(), account);

    auto withdrawals = collectWithdrawals(file, baseCurrency, today, accountById);
    auto& dashboardWithdrawals = withdrawals.items;
    qCDebug(lcFinancialDashboard) << "Financial dashboard withdrawal collection:" << timer.restart() << "ms, transactions:" << withdrawals.transactionCount;

    // The native daily report supplies base-currency values for each account.
    // Fold stock rows into their parent investment account for dashboard display.
    QMap<QString, MyMoneyMoney> nativeAccountValues;
    const auto nativeAccountMap = nativeNetWorth.value(QStringLiteral("accountValues")).toMap();
    bool usingNativeAccounts = nativeNetWorth.contains(QStringLiteral("accountValues"));
    MyMoneyMoney nativeAllAccounts;
    for (auto it = nativeAccountMap.cbegin(); it != nativeAccountMap.cend(); ++it) {
        if (!it.value().canConvert<MyMoneyMoney>() || !accountById.contains(it.key())) {
            usingNativeAccounts = false;
            break;
        }
        const auto account = accountById.value(it.key());
        const auto value = it.value().value<MyMoneyMoney>();
        const auto id = account.accountType() == Account::Type::Stock ? account.parentAccountId() : account.id();
        if (!accountById.contains(id)) {
            usingNativeAccounts = false;
            break;
        }
        nativeAccountValues[id] += value;
        nativeAllAccounts += value;
    }
    const auto showAllAccounts = KMyMoneySettings::showAllAccounts();
    const bool hideZeroBalanceAccounts = KMyMoneySettings::hideZeroBalanceAccountsHome() && !showAllAccounts;
    if (usingNativeAccounts) {
        for (const auto& account : std::as_const(accounts)) {
            if (account.isClosed() && !showAllAccounts)
                continue;
            const auto type = account.accountType();
            if (account.isIncomeExpense() || type == Account::Type::Stock)
                continue;
            const auto value = nativeAccountValues.value(account.id());
            if (type == Account::Type::Investment) {
                // A zero-value holding can still contain shares (for example,
                // when no price is available). Use native quantities for visibility.
                bool visible = !value.isZero() || !file->balance(account.id(), today).isZero();
                for (const auto& id : account.accountList()) {
                    if (!hideZeroBalanceAccounts || !file->balance(id, today).isZero()) {
                        visible = true;
                        break;
                    }
                }
                if (visible)
                    assets.append(account);
                continue;
            }
            if (value.isZero()) {
                if (hideZeroBalanceAccounts && file->balance(account.id(), today).isZero())
                    continue;
                if (!account.accountList().isEmpty() && file->transactionCount(account.id()) == 0)
                    continue;
            }
            switch (type) {
            case Account::Type::Checkings:
            case Account::Type::Savings:
            case Account::Type::Cash:
            case Account::Type::Asset:
            case Account::Type::AssetLoan:
                assets.append(account);
                break;
            case Account::Type::CreditCard:
            case Account::Type::Liability:
            case Account::Type::Loan:
                liabilities.append(account);
                break;
            default:
                break;
            }
        }
    }
    std::stable_sort(assets.begin(), assets.end(), accountNameLess);
    std::stable_sort(liabilities.begin(), liabilities.end(), accountNameLess);
    MyMoneyMoney nativeVisibleAssets, nativeVisibleLiabilities;
    for (const auto& account : std::as_const(assets))
        nativeVisibleAssets += nativeAccountValues.value(account.id());
    for (const auto& account : std::as_const(liabilities))
        nativeVisibleLiabilities += nativeAccountValues.value(account.id());
    const auto nativeHistoryValues = nativeNetWorth.value(QStringLiteral("history")).toList();
    // Preserve the existing Home account visibility policy. Never silently
    // use a partial total if native nonzero rows are hidden by that policy.
    if (nativeHistoryValues.isEmpty() || !nativeHistoryValues.last().canConvert<MyMoneyMoney>()
        || nativeAllAccounts != nativeHistoryValues.last().value<MyMoneyMoney>()
        || nativeVisibleAssets + nativeVisibleLiabilities != nativeAllAccounts) {
        usingNativeAccounts = false;
    }
    if (usingNativeAccounts) {
        for (const auto& account : std::as_const(accounts)) {
            const auto value = nativeAccountValues.value(account.id());
            if (value.isZero())
                continue;
            const auto& visible = account.accountGroup() == Account::Type::Liability ? liabilities : assets;
            if (std::none_of(visible.cbegin(), visible.cend(), [&](const MyMoneyAccount& item) { return item.id() == account.id(); })) {
                usingNativeAccounts = false;
                break;
            }
        }
    }
    auto nativeDisplayValue = [&](const MyMoneyMoney& value) {
        return dashboardMoneyText(value, baseCurrency, prec);
    };
    const auto& netAssets = nativeVisibleAssets;
    const auto& netLiabilities = nativeVisibleLiabilities;
    auto accountRows = [&](const QList<MyMoneyAccount>& list, bool liability) {
        QString html;
        int row = 0;
        for (const auto& account : list) {
            const auto rawValue = nativeAccountValues.value(account.id());
            const auto value = liability
                ? rawValue * MyMoneyAccount::balanceFactor(account.accountType())
                : rawValue;
            html += QString("<tr class=\"row-%1\"><td>%2%3%4</td><td class=\"right nowrap\">%5</td></tr>")
                        .arg(row++ & 0x01 ? "even" : "odd",
                             link(ViewLedger, QString("?id=%1").arg(account.id())),
                             account.name().toHtmlEscaped(),
                             linkend(),
                             showColoredAmount(nativeDisplayValue(value), value.isNegative()));
        }
        return html;
    };
    const auto assetsHtml = accountRows(assets, false);
    const auto liabilitiesHtml = accountRows(liabilities, true);
    qCDebug(lcFinancialDashboard) << "Native account valuations:" << usingNativeAccounts << "rows:" << nativeAccountMap.size();

    const auto netWorth = netAssets + netLiabilities;
    const auto shownLiabilities = netLiabilities * MyMoneyAccount::balanceFactor(Account::Type::Liability);

    const auto amountAssets = nativeDisplayValue(netAssets);
    const auto amountLiabilities = nativeDisplayValue(shownLiabilities);
    const auto amountNetWorth = nativeDisplayValue(netWorth);

    QString financialSummary;
    financialSummary += "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\" class=\"summarytable\">";
    financialSummary += QString("<tr class=\"item\"><td colspan=\"2\"><b>%1</b></td></tr>").arg(i18n("Assets"));
    financialSummary += assetsHtml;
    financialSummary += QString("<tr style=\"font-weight:bold;\"><td>%1</td><td class=\"right nowrap\">%2</td></tr>")
                            .arg(i18n("Total Assets"), showColoredAmount(amountAssets, netAssets.isNegative()));

    if (!liabilities.isEmpty()) {
        financialSummary += QString("<tr class=\"item\"><td colspan=\"2\"><b>%1</b></td></tr>").arg(i18n("Liabilities"));
        financialSummary += liabilitiesHtml;
        financialSummary += QString("<tr style=\"font-weight:bold;\"><td>%1</td><td class=\"right nowrap\">%2</td></tr>")
                                .arg(i18n("Total Liabilities"),
                                     showColoredAmount(amountLiabilities, shownLiabilities.isNegative()));
    }

    financialSummary += QString(
                            "<tr><td colspan=\"2\"><hr></td></tr>"
                            "<tr style=\"font-weight:bold; font-size:125%;\"><td>%1</td>"
                            "<td class=\"right nowrap\">%2</td></tr>")
                            .arg(i18n("Net Worth"), showColoredAmount(amountNetWorth, netWorth.isNegative()));
    financialSummary += "</table>";

    qCDebug(lcFinancialDashboard) << "Financial dashboard current balances:" << timer.restart() << "ms";

    auto signedMoneyText = [&](const MyMoneyMoney& value) {
        return showColoredAmount(nativeDisplayValue(value), value.isNegative());
    };

    const QStringList nativeTotalKeys{QStringLiteral("monthIncome"), QStringLiteral("monthExpenses"),
                                      QStringLiteral("yearIncome"), QStringLiteral("yearExpenses")};
    const bool usingNativeIncomeExpense = std::all_of(nativeTotalKeys.cbegin(), nativeTotalKeys.cend(), [&](const QString& key) {
        return nativeIncomeExpense.value(key).canConvert<MyMoneyMoney>();
    }) && nativeIncomeExpense.contains(QStringLiteral("monthCategories"))
       && nativeIncomeExpense.contains(QStringLiteral("yearCategories"));
    auto categoryTotals = [](const QVariantMap& values) {
        QMap<QString, MyMoneyMoney> result;
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            result.insert(it.key(), it.value().value<MyMoneyMoney>());
        return result;
    };
    const auto monthTotals = categoryTotals(nativeIncomeExpense.value(QStringLiteral("monthCategories")).toMap());
    const auto yearTotals = categoryTotals(nativeIncomeExpense.value(QStringLiteral("yearCategories")).toMap());
    const auto monthIncome = nativeIncomeExpense.value(QStringLiteral("monthIncome")).value<MyMoneyMoney>();
    const auto monthExpenses = nativeIncomeExpense.value(QStringLiteral("monthExpenses")).value<MyMoneyMoney>();
    const auto yearIncome = nativeIncomeExpense.value(QStringLiteral("yearIncome")).value<MyMoneyMoney>();
    const auto yearExpenses = nativeIncomeExpense.value(QStringLiteral("yearExpenses")).value<MyMoneyMoney>();
    qCDebug(lcFinancialDashboard) << "Native income/expense totals available:" << usingNativeIncomeExpense;

    const double monthIncomeAbs = qAbs(monthIncome.toDouble());
    const double monthExpensesAbs = qAbs(monthExpenses.toDouble());
    const double yearIncomeAbs = qAbs(yearIncome.toDouble());
    const double yearExpensesAbs = qAbs(yearExpenses.toDouble());
    const double maxIncomeExpense =
        qMax(qMax(monthIncomeAbs, monthExpensesAbs),
             qMax(yearIncomeAbs, yearExpensesAbs));
    auto incomeBarPercent = [&](double value) {
        if (maxIncomeExpense <= 0.0)
            return QStringLiteral("0");
        return QString::number(qMax(1, qRound(value / maxIncomeExpense * 100.0)));
    };

    // Clicking a summary bar reloads Home with a detail mode.
    QString dashboardIncomeExpenseMode = arguments.value(QStringLiteral("mode")).toString();
    if (dashboardIncomeExpenseMode == QLatin1String("dashboard-summary"))
        dashboardIncomeExpenseMode.clear();
    const QStringList validDetailModes{
        QStringLiteral("dashboard-month-income"),
        QStringLiteral("dashboard-month-expenses"),
        QStringLiteral("dashboard-year-income"),
        QStringLiteral("dashboard-year-expenses"),
    };
    if (!dashboardIncomeExpenseMode.isEmpty()
        && !validDetailModes.contains(dashboardIncomeExpenseMode)) {
        dashboardIncomeExpenseMode.clear();
    }
    QString incomeExpenseDetailPanel;
    QString categoryScrollHtml;
    QString categoryPreviewHtml;
    bool detailHasReversals = false;
    if (usingNativeIncomeExpense && !dashboardIncomeExpenseMode.isEmpty()) {
        const bool detailIsMonth =
            dashboardIncomeExpenseMode.contains(QStringLiteral("-month-"));
        const bool detailIsIncome =
            dashboardIncomeExpenseMode.endsWith(QStringLiteral("-income"));
        const auto detailType =
            detailIsIncome ? Account::Type::Income : Account::Type::Expense;

        const auto& periodTotals = detailIsMonth ? monthTotals : yearTotals;
        struct DashboardCategory {
            QString id;
            QString label;
            MyMoneyMoney amount;
        };
        QList<DashboardCategory> detailCategories;
        for (auto it = periodTotals.cbegin(); it != periodTotals.cend(); ++it) {
            if (accountById.value(it.key()).accountType() != detailType)
                continue;
            // Reports returns cash-flow signs: normal expenses are negative.
            const auto categoryTotal = detailIsIncome ? it.value() : it.value() * MyMoneyMoney::MINUS_ONE;
            if (categoryTotal.isZero())
                continue;
            DashboardCategory item;
            item.id = it.key();
            item.label = file->account(it.key()).name().toHtmlEscaped();
            item.amount = categoryTotal;
            detailHasReversals = detailHasReversals || categoryTotal.isNegative();
            detailCategories.append(item);
        }

        std::sort(detailCategories.begin(), detailCategories.end(),
                  [](const DashboardCategory& a, const DashboardCategory& b) {
                      return a.amount.abs() > b.amount.abs();
                  });

        const double detailLargest =
            detailCategories.isEmpty()
                ? 0.0
                : detailCategories.first().amount.abs().toDouble();

        const QString detailKind =
            detailIsIncome ? i18n("Income") : i18n("Expenses");
        const QString detailPeriod =
            detailIsMonth
                ? QLocale().toString(today, QStringLiteral("MMMM yyyy"))
                : QString::number(today.year());
        QString detailRows;
        const auto& detailPalette = dashboardBarColors();
        QString firstTenRows;
        int detailPaletteIndex = 0;
        for (const auto& item : std::as_const(detailCategories)) {
            const QString detailColor =
                detailPalette.at(detailPaletteIndex++ % detailPalette.size());
            const int width =
                detailLargest <= 0.0
                    ? 0
                    : qMax(2, qRound(item.amount.abs().toDouble()
                                    / detailLargest * 100.0));

            QMap<QString, QString> detailRowValues;
            detailRowValues.insert(
                QStringLiteral("detailHref"),
                QStringLiteral("/ledger?id=%1").arg(item.id));
            detailRowValues.insert(QStringLiteral("detailLabel"), item.label);
            detailRowValues.insert(
                QStringLiteral("detailAmount"),
                signedMoneyText(item.amount));
            detailRowValues.insert(
                QStringLiteral("detailWidth"),
                QString::number(width));
            detailRowValues.insert(QStringLiteral("detailColor"), detailColor);

            const QString detailRowFallback =
                QStringLiteral(
                    "<tr>"
                    "<td width=\"34%\">"
                    "<a href=\"{{detailHref}}\">{{detailLabel}}</a></td>"
                    "<td width=\"46%\">"
                    "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\">"
                    "<tr height=\"18\"><td width=\"{{detailWidth}}%\" "
                    "bgcolor=\"#808080\">&nbsp;</td><td>&nbsp;</td></tr>"
                    "</table></td>"
                    "<td width=\"20%\" align=\"right\">"
                    "<a href=\"{{detailHref}}\"><b>{{detailAmount}}</b></a>"
                    "</td></tr>");

            detailRows +=
                loadDashboardPanel(QStringLiteral("income-expenses-detail-row.html"),
                                   detailRowValues,
                                   detailRowFallback);
            if (detailPaletteIndex == 10)
                firstTenRows = detailRows;
        }

        if (detailRows.isEmpty()) {
            detailRows = QStringLiteral("<tr><td colspan=\"3\" align=\"center\">%1</td></tr>")
                             .arg(i18n("No matching transactions.").toHtmlEscaped());
        }

        QMap<QString, QString> detailPanelValues;
        detailPanelValues.insert(QStringLiteral("detailKind"), detailKind.toHtmlEscaped());
        detailPanelValues.insert(QStringLiteral("detailPeriod"), detailPeriod.toHtmlEscaped());
        detailPanelValues.insert(QStringLiteral("backLabel"), i18n("Back").toHtmlEscaped());
        detailPanelValues.insert(QStringLiteral("moneyColor"), QApplication::palette().color(QPalette::Link).name(QColor::HexRgb));
        detailPanelValues.insert(
            QStringLiteral("detailBackHref"),
            QStringLiteral("/homeplugin?plugin=financialdashboard&amp;item=overview&amp;mode=dashboard-summary"));
        detailPanelValues.insert(QStringLiteral("detailRows"), detailRows);
        const auto categoryTable = [](const QString& rows) {
            return QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\">%1</table>").arg(rows);
        };
        detailPanelValues.insert(QStringLiteral("detailBody"), categoryTable(detailRows));
        if (detailCategories.size() > 10) {
            const auto style = QStringLiteral("<style>a { color:%1; text-decoration:none; }</style>")
                .arg(detailPanelValues.value(QStringLiteral("moneyColor")));
            categoryScrollHtml = style + categoryTable(detailRows);
            categoryPreviewHtml = style + categoryTable(firstTenRows);
            detailPanelValues.insert(QStringLiteral("detailBody"), QStringLiteral("<!-- dashboard-category-scroll -->"));
        }

        const QString detailPanelFallback =
            QStringLiteral(
                "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\">"
                "<tr><td><b>{{detailKind}} &mdash; {{detailPeriod}}</b></td>"
                "<td align=\"right\">"
                "<a href=\"{{detailBackHref}}\" style=\"color:{{moneyColor}};\">&#8592;&nbsp;{{backLabel}}</a></td>"
                "</tr><tr><td colspan=\"2\">"
                "<table width=\"100%\">{{detailRows}}</table>"
                "</td></tr></table>");

        incomeExpenseDetailPanel =
            loadDashboardPanel(
                QStringLiteral("income-expenses-detail.html"),
                detailPanelValues,
                detailPanelFallback);
    }

    std::sort(dashboardWithdrawals.begin(), dashboardWithdrawals.end(),
              [](const DashboardWithdrawal& a, const DashboardWithdrawal& b) {
                  return a.amount > b.amount;
              });
    while (dashboardWithdrawals.size() > 10)
        dashboardWithdrawals.removeLast();

    // Historical net worth values are supplied by the native Reports plugin.
    qCDebug(lcFinancialDashboard) << "Financial dashboard detail and withdrawals:" << timer.restart() << "ms";
    QList<MyMoneyMoney> netWorthHistory;
    const auto nativeHistory = nativeNetWorth.value(QStringLiteral("history")).toList();
    const bool usingNativeHistory = nativeHistory.size() == 121
        && std::all_of(nativeHistory.cbegin(), nativeHistory.cend(), [](const QVariant& value) {
               return value.canConvert<MyMoneyMoney>();
           });
    if (usingNativeHistory) {
        for (const auto& value : nativeHistory)
            netWorthHistory.append(value.value<MyMoneyMoney>());
    } else {
        qCWarning(lcFinancialDashboard) << "Native net worth unavailable";
    }
    qCDebug(lcFinancialDashboard) << "Financial dashboard historical valuation:" << timer.restart() << "ms";

    const auto netWorthChart = usingNativeHistory
        ? renderNetWorthChart(netWorthHistory, baseCurrency, today) : QString();

    QMap<QString, QString> panelValues;
    const auto palette = QApplication::palette();
    auto paletteColor = [&](QPalette::ColorRole role) {
        return palette.color(role).name(QColor::HexRgb);
    };
    panelValues.insert(QStringLiteral("assetsPanelTitle"), i18n("Assets, Liabilities & Net Worth").toHtmlEscaped());
    panelValues.insert(QStringLiteral("incomeExpensesPanelTitle"), i18n("Income vs Expenses").toHtmlEscaped());
    panelValues.insert(QStringLiteral("withdrawalsPanelTitle"), i18n("Top 10 Withdrawals — Last 30 Days").toHtmlEscaped());
    panelValues.insert(QStringLiteral("netWorthPanelTitle"), i18n("Net Worth — 10 Years").toHtmlEscaped());
    panelValues.insert(QStringLiteral("balanceLabel"), i18n("Balance (%1)", baseCurrency.id()).toHtmlEscaped());
    panelValues.insert(QStringLiteral("incomeLabel"), i18n("Income").toHtmlEscaped());
    panelValues.insert(QStringLiteral("expensesLabel"), i18n("Expenses").toHtmlEscaped());
    panelValues.insert(QStringLiteral("currentMonthLabel"), i18n("Current Month").toHtmlEscaped());
    panelValues.insert(QStringLiteral("currentYearLabel"), i18n("Current Year").toHtmlEscaped());
    panelValues.insert(QStringLiteral("currentNetWorthLabel"), i18n("Current Net Worth").toHtmlEscaped());
    panelValues.insert(QStringLiteral("netWorthChartAlt"), i18n("Net Worth history").toHtmlEscaped());
    panelValues.insert(QStringLiteral("textColor"), paletteColor(QPalette::Text));
    panelValues.insert(QStringLiteral("moneyColor"), paletteColor(QPalette::Link));
    panelValues.insert(QStringLiteral("panelBackgroundColor"), paletteColor(QPalette::Base));
    panelValues.insert(QStringLiteral("panelBorderColor"), paletteColor(QPalette::Mid));
    panelValues.insert(QStringLiteral("headerTextColor"), paletteColor(QPalette::HighlightedText));
    panelValues.insert(QStringLiteral("assetsLabel"), i18n("Assets").toHtmlEscaped());
    panelValues.insert(QStringLiteral("assetsRows"), assetsHtml);
    panelValues.insert(QStringLiteral("totalAssetsLabel"), i18n("Total Assets").toHtmlEscaped());
    panelValues.insert(QStringLiteral("totalAssets"),
                       showColoredAmount(amountAssets, netAssets.isNegative()));
    panelValues.insert(QStringLiteral("liabilitiesLabel"), i18n("Liabilities").toHtmlEscaped());
    panelValues.insert(QStringLiteral("liabilitiesRows"), liabilitiesHtml);
    panelValues.insert(QStringLiteral("totalLiabilitiesLabel"), i18n("Total Liabilities").toHtmlEscaped());
    panelValues.insert(QStringLiteral("totalLiabilities"),
                       showColoredAmount(amountLiabilities, shownLiabilities.isNegative()));
    panelValues.insert(QStringLiteral("netWorthLabel"), i18n("Net Worth").toHtmlEscaped());
    panelValues.insert(QStringLiteral("netWorth"),
                       showColoredAmount(amountNetWorth, netWorth.isNegative()));
    panelValues.insert(QStringLiteral("monthIncome"), signedMoneyText(monthIncome));
    panelValues.insert(QStringLiteral("monthExpenses"), signedMoneyText(monthExpenses * MyMoneyMoney::MINUS_ONE));
    panelValues.insert(QStringLiteral("yearIncome"), signedMoneyText(yearIncome));
    panelValues.insert(QStringLiteral("yearExpenses"), signedMoneyText(yearExpenses * MyMoneyMoney::MINUS_ONE));
    panelValues.insert(QStringLiteral("monthIncomePercent"), incomeBarPercent(monthIncomeAbs));
    panelValues.insert(QStringLiteral("monthExpensesPercent"), incomeBarPercent(monthExpensesAbs));
    panelValues.insert(QStringLiteral("yearIncomePercent"), incomeBarPercent(yearIncomeAbs));
    panelValues.insert(QStringLiteral("yearExpensesPercent"), incomeBarPercent(yearExpensesAbs));
    panelValues.insert(QStringLiteral("monthIncomeHref"),
                       QStringLiteral("/homeplugin?plugin=financialdashboard&amp;item=overview&amp;mode=dashboard-month-income"));
    panelValues.insert(QStringLiteral("monthExpensesHref"),
                       QStringLiteral("/homeplugin?plugin=financialdashboard&amp;item=overview&amp;mode=dashboard-month-expenses"));
    panelValues.insert(QStringLiteral("yearIncomeHref"),
                       QStringLiteral("/homeplugin?plugin=financialdashboard&amp;item=overview&amp;mode=dashboard-year-income"));
    panelValues.insert(QStringLiteral("yearExpensesHref"),
                       QStringLiteral("/homeplugin?plugin=financialdashboard&amp;item=overview&amp;mode=dashboard-year-expenses"));
    panelValues.insert(QStringLiteral("withdrawalRows"), renderWithdrawalRows(dashboardWithdrawals, baseCurrency, prec));

    panelValues.insert(QStringLiteral("netWorthChart"), netWorthChart);
    panelValues.insert(QStringLiteral("netWorthHistoryCurrent"),
                       signedMoneyText(netWorthHistory.isEmpty()
                                           ? MyMoneyMoney()
                                           : netWorthHistory.last()));

    QString liabilitiesBlock;
    if (!liabilities.isEmpty()) {
        const QString liabilitiesFallback =
            QStringLiteral(
                "<tr><td colspan=\"2\"><b>{{liabilitiesLabel}}</b></td></tr>"
                "<tr><td colspan=\"2\"><hr size=\"1\"></td></tr>"
                "{{liabilitiesRows}}"
                "<tr style=\"font-weight:bold;\">"
                "<td>{{totalLiabilitiesLabel}}</td>"
                "<td class=\"right nowrap\">{{totalLiabilities}}</td></tr>");
        liabilitiesBlock =
            loadDashboardPanel(QStringLiteral("assets-liabilities.html"),
                               panelValues,
                               liabilitiesFallback);
    }
    panelValues.insert(QStringLiteral("liabilitiesBlock"), liabilitiesBlock);

    const QString assetsFallback =
        QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\" class=\"displayblock\">"
                       "<tr><td class=\"summaryheader\">{{assetsPanelTitle}}</td></tr>"
                       "<tr><td>")
        + financialSummary
        + QStringLiteral("</td></tr></table>");

    const QString incomeFallback =
        QStringLiteral("<table width=\"100%\" class=\"displayblock\">"
                       "<tr><td class=\"summaryheader\">{{incomeExpensesPanelTitle}}</td></tr>"
                       "<tr><td>%1</td></tr>"
                       "</table>")
            .arg(i18n("Current month and current year chart will appear here.").toHtmlEscaped());
    const QString withdrawalsFallback =
        QStringLiteral("<table width=\"100%\" class=\"displayblock\">"
                       "<tr><td class=\"summaryheader\">{{withdrawalsPanelTitle}}</td></tr>"
                       "<tr><td>%1</td></tr>"
                       "</table>")
            .arg(i18n("Largest-withdrawal bars will appear here.").toHtmlEscaped());
    const QString netWorthFallback =
        QStringLiteral("<table width=\"100%\" class=\"displayblock\">"
                       "<tr><td class=\"summaryheader\">{{netWorthPanelTitle}}</td></tr>"
                       "<tr><td>%1</td></tr>"
                       "</table>")
            .arg(i18n("Historical net-worth chart will appear here.").toHtmlEscaped());

    auto unavailablePanel = [&](const QString& title) {
        const auto message = pPlugins.data.value(QStringLiteral("reportsview"), nullptr)
            ? i18n("Native report data is unavailable or could not be reconciled.")
            : i18n("Enable the Reports plugin to display this panel.");
        return QStringLiteral("<table width=\"100%\" class=\"displayblock\"><tr><td class=\"summaryheader\">%1</td></tr>"
                              "<tr><td>%2</td></tr></table>").arg(title, message.toHtmlEscaped());
    };
    QString assetsPanel = usingNativeAccounts
        ? loadDashboardPanel(QStringLiteral("assets.html"), panelValues, assetsFallback)
        : unavailablePanel(panelValues.value(QStringLiteral("assetsPanelTitle")));
    const auto summaryChart = loadDashboardPanel(QStringLiteral("income-expenses.html"), panelValues, incomeFallback);
    QString incomePanel = !usingNativeIncomeExpense
        ? unavailablePanel(panelValues.value(QStringLiteral("incomeExpensesPanelTitle")))
        : dashboardIncomeExpenseMode.isEmpty() ? summaryChart : incomeExpenseDetailPanel;
    const bool summaryHasReversals = monthIncome.isNegative() || yearIncome.isNegative()
        || monthExpenses.isPositive() || yearExpenses.isPositive();
    if (usingNativeIncomeExpense && (dashboardIncomeExpenseMode.isEmpty() ? summaryHasReversals : detailHasReversals)) {
        incomePanel += QStringLiteral("<p><small>%1</small></p>")
            .arg(i18n("Negative amounts are net reversals. Bar lengths show absolute amounts.").toHtmlEscaped());
    }
    auto* host = findDashboardHost();
    if (m_categoryScroll && !m_categoryScroll->matches(host)) {
        delete m_categoryScroll;
        m_categoryScroll = nullptr;
    }
    const auto categoryMarker = QStringLiteral("<!-- dashboard-category-scroll -->");
    if (host && !categoryScrollHtml.isEmpty() && incomePanel.contains(categoryMarker)) {
        if (!m_categoryScroll)
            m_categoryScroll = new DashboardAccountScroll(host, this, false);
        QTextDocument preview;
        constexpr int categoryWidth = 500;
        prepareDashboardDocument(preview, host->font(), categoryPreviewHtml, categoryWidth);
        const int categoryHeight = qMax(1, static_cast<int>(std::ceil(preview.size().height())) + 2);
        const auto placeholder = m_categoryScroll->setContent(categoryScrollHtml, categoryWidth, categoryHeight);
        incomePanel.replace(categoryMarker, placeholder.isEmpty() ? categoryScrollHtml : placeholder);
        if (placeholder.isEmpty())
            m_categoryScroll->clear();
    } else {
        if (m_categoryScroll)
            m_categoryScroll->clear();
        incomePanel.replace(categoryMarker, categoryScrollHtml);
    }
    if (m_accountScroll && !m_accountScroll->matches(host)) {
        delete m_accountScroll;
        m_accountScroll = nullptr;
    }
    if (host && usingNativeAccounts) {
        const auto accountList = loadDashboardPanel(QStringLiteral("assets-scroll-list.html"), panelValues, QString());
        const auto totals = loadDashboardPanel(QStringLiteral("assets-scroll-totals.html"), panelValues, QString());
        if (!accountList.isEmpty() && !totals.isEmpty()) {
            constexpr int minColumnWidth = 500;
            auto contentHeight = [&](const QString& html) {
                QTextDocument document;
                prepareDashboardDocument(document, host->font(), html, minColumnWidth);
                return static_cast<int>(std::ceil(document.size().height()));
            };
            // Use the summary chart's natural height even while a category
            // drill-down is open. Reserve room for the three fixed totals.
            const int height = qBound(100, contentHeight(summaryChart) - contentHeight(totals) - 8, 260);
            // Prefer the ordinary Home document for short account lists.
            // Allow a small amount of extra height rather than clipping
            // a nearly fitting list merely to match the chart exactly.
            constexpr int fitAllowance = 48;
            QTextDocument accountPreview;
            prepareDashboardDocument(accountPreview, host->font(), accountList, minColumnWidth);
            if (static_cast<int>(std::ceil(accountPreview.size().height())) <= height + fitAllowance) {
                if (m_accountScroll)
                    m_accountScroll->clear();
                assetsPanel = accountList + totals;
            } else {
                if (!m_accountScroll)
                    m_accountScroll = new DashboardAccountScroll(host, this);
                const auto placeholder = m_accountScroll->setContent(accountList, minColumnWidth, height, &accountPreview);
                if (!placeholder.isEmpty())
                    assetsPanel = placeholder + totals;
                else
                    m_accountScroll->clear();
            }
        } else if (m_accountScroll) {
            m_accountScroll->clear();
        }
    } else if (m_accountScroll) {
        m_accountScroll->clear();
    }
    QString withdrawalsPanel =
        loadDashboardPanel(QStringLiteral("withdrawals.html"), panelValues, withdrawalsFallback);
    if (withdrawals.unvaluedTransactions > 0) {
        withdrawalsPanel += QStringLiteral("<p><small>%1</small></p>")
            .arg(i18np("Withdrawal ranking may be incomplete: %1 expense transaction omitted because an exchange rate is unavailable.",
                       "Withdrawal ranking may be incomplete: %1 expense transactions omitted because an exchange rate is unavailable.",
                       withdrawals.unvaluedTransactions).toHtmlEscaped());
    }
    const QString netWorthPanel = usingNativeHistory
        ? loadDashboardPanel(QStringLiteral("networth.html"), panelValues, netWorthFallback)
        : unavailablePanel(panelValues.value(QStringLiteral("netWorthPanelTitle")));

    QMap<QString, QString> dashboardLayoutValues = panelValues;
    dashboardLayoutValues.insert(QStringLiteral("topLeftPanel"), assetsPanel);
    dashboardLayoutValues.insert(QStringLiteral("topRightPanel"), incomePanel);
    dashboardLayoutValues.insert(QStringLiteral("bottomLeftPanel"), withdrawalsPanel);
    dashboardLayoutValues.insert(QStringLiteral("bottomRightPanel"), netWorthPanel);

    const QString dashboardLayoutFallback =
        QStringLiteral("<table width=\"97%\" cellspacing=\"8\" cellpadding=\"0\" align=\"center\">"
                       "<tr><td width=\"50%\" valign=\"top\">{{topLeftPanel}}</td>"
                       "<td width=\"50%\" valign=\"top\">{{topRightPanel}}</td></tr>"
                       "<tr><td width=\"50%\" valign=\"top\">{{bottomLeftPanel}}</td>"
                       "<td width=\"50%\" valign=\"top\">{{bottomRightPanel}}</td></tr>"
                       "</table>");

    qCDebug(lcFinancialDashboard) << "Financial dashboard chart and presentation:" << timer.elapsed() << "ms";
    return loadDashboardPanel(QStringLiteral("dashboard-layout.html"),
                              dashboardLayoutValues,
                              dashboardLayoutFallback);
}

K_PLUGIN_CLASS_WITH_JSON(FinancialDashboard, "financialdashboard.json")

#include "financialdashboard.moc"
