/*

    SPDX-FileCopyrightText: 2018 Łukasz Wojniłowicz <lukasz.wojnilowicz@gmail.com>
    SPDX-FileCopyrightText: 2021 Dawid Wróbel <me@dawidwrobel.com>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "reportsview.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QDebug>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QVariantList>
#include <QVariantMap>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KLocalizedString>
#include <KPluginFactory>

// ----------------------------------------------------------------------------
// Project Includes

#include "kmymoneysettings.h"
#include "kmymoneyutils.h"
#include "kreportchartview.h"
#include "kreportsview.h"
#include "mymoneyenums.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneysecurity.h"
#include "pivotgrid.h"
#include "pivottable.h"
#include "reportsviewenums.h"
#include "viewinterface.h"

#define VIEW_LEDGER "ledger"

namespace {
Q_LOGGING_CATEGORY(lcDashboardReports, "kmymoney.reports.dashboard", QtWarningMsg)
}

ReportsView::ReportsView(QObject* parent, const KPluginMetaData& metaData, const QVariantList& args)
    : KMyMoneyPlugin::Plugin(parent, metaData, args)
    , m_view(nullptr)
{
    // For information, announce that we have been loaded.
    qDebug("Plugins: reportsview loaded");
}

ReportsView::~ReportsView()
{
    qDebug("Plugins: reportsview unloaded");
}

void ReportsView::plug(KXMLGUIFactory* guiFactory)
{
    Q_UNUSED(guiFactory)
    m_view = new KReportsView;
    viewInterface()->addView(m_view, i18n("Reports"), View::Reports, Icons::Icon::Reports);
}

void ReportsView::unplug()
{
    viewInterface()->removeView(View::Reports);
}

QVariant ReportsView::requestData(const QString& arg, uint type)
{
    switch (type) {
    case eWidgetPlugin::WidgetType::NetWorthForecast:
        return QVariant::fromValue(netWorthForecast());
    case eWidgetPlugin::WidgetType::NetWorthForecastWithArgs:
        return QVariant::fromValue(netWorthForecast(arg));
    case eWidgetPlugin::WidgetType::Budget:
        return QVariant(budget());
    case eWidgetPlugin::WidgetType::NetWorthHistory: {
        // Data-only request: 120 completed months plus today.
        const auto today = QDate::fromString(arg, Qt::ISODate);
        if (!today.isValid())
            return {};
        QElapsedTimer timer;
        timer.start();
        const QDate firstMonth(today.year(), today.month(), 1);
        const auto begin = firstMonth.addYears(-10);
        auto report = [](const QDate& from, const QDate& to, bool daily, QVariantMap* accountValues = nullptr) {
            MyMoneyReport cfg(eMyMoney::Report::RowType::AssetLiability,
                              static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                              eMyMoney::TransactionFilter::Date::UserDefined,
                              eMyMoney::Report::DetailLevel::Total,
                              eMyMoney::Report::Origin::Generated,
                              i18n("Net Worth History"), i18n("Generated Report"));
            cfg.setDateFilter(from, to);
            cfg.setColumnsAreDays(daily);
            cfg.setConvertCurrency(true);
            cfg.setIncludingSchedules(false);
            cfg.setIncludingForecast(false);
            reports::PivotTable table(cfg);
            const auto grid = table.grid();
            const auto row = grid.m_total.value(reports::eActual);
            const int columns = table.columnCount();
            // The totals row can contain additional allocated cells. Only the
            // logical columns used by the native report renderer are populated.
            if (columns <= 0 || row.size() < columns) {
                qCWarning(lcDashboardReports) << "Native net worth invalid grid size:" << row.size() << columns;
                return reports::PivotGridRow();
            }
            // Return individual account valuations in base currency, using
            // the same final logical column and sign convention as the grand total.
            if (accountValues) {
                MyMoneyMoney sum;
                QVariantMap extracted;
                for (auto group = grid.cbegin(); group != grid.cend(); ++group) {
                    for (auto inner = group.value().cbegin(); inner != group.value().cend(); ++inner) {
                        for (auto account = inner.value().cbegin(); account != inner.value().cend(); ++account) {
                            const auto cells = account.value().value(reports::eActual);
                            const auto id = account.key().id();
                            if (cells.size() < columns || extracted.contains(id))
                                return reports::PivotGridRow();
                            MyMoneyMoney value(cells.at(columns - 1));
                            if (group.value().m_inverted)
                                value = -value;
                            extracted.insert(id, QVariant::fromValue(value));
                            sum += value;
                        }
                    }
                }
                if (sum != MyMoneyMoney(row.at(columns - 1))) {
                    qCWarning(lcDashboardReports) << "Native account valuations do not reconcile to report total";
                    return reports::PivotGridRow();
                }
                *accountValues = extracted;
            }
            reports::PivotGridRow result;
            result.reserve(columns);
            for (int column = 0; column < columns; ++column)
                result.append(row.at(column));
            return result;
        };
        try {
            const auto history = report(begin, firstMonth.addDays(-1), false);
            QVariantMap accountValues;
            const auto current = report(today, today, true, &accountValues);
            // Running-sum reports have an opening-balance column at index 0.
            if (history.size() != 121 || current.size() != 2) {
                qCWarning(lcDashboardReports) << "Native net worth unexpected column counts:" << history.size() << current.size();
                return {};
            }
            QVariantList values;
            for (int i = 1; i < history.size(); ++i)
                values.append(QVariant::fromValue(MyMoneyMoney(history.at(i))));
            values.append(QVariant::fromValue(MyMoneyMoney(current.at(1))));
            qCDebug(lcDashboardReports) << "Native net worth report:" << timer.elapsed() << "ms, points:" << values.size();
            QVariantMap result;
            result.insert(QStringLiteral("history"), values);
            result.insert(QStringLiteral("accountValues"), accountValues);
            return result;
        } catch (const MyMoneyException&) {
            qCWarning(lcDashboardReports) << "Native net worth report failed";
            return {};
        }
    }
    case eWidgetPlugin::WidgetType::IncomeExpenseHistory: {
        const auto today = QDate::fromString(arg, Qt::ISODate);
        if (!today.isValid())
            return {};
        QElapsedTimer timer;
        timer.start();
        try {
            MyMoneyReport cfg(eMyMoney::Report::RowType::ExpenseIncome,
                              static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                              eMyMoney::TransactionFilter::Date::UserDefined,
                              eMyMoney::Report::DetailLevel::All,
                              eMyMoney::Report::Origin::Generated,
                              i18n("Income and Expenses"), i18n("Generated Report"));
            cfg.setDateFilter(QDate(today.year(), 1, 1), today);
            cfg.setColumnsAreDays(false);
            cfg.setConvertCurrency(true);
            cfg.setIncludingSchedules(false);
            cfg.setIncludingForecast(false);
            cfg.setIncludingTransfers(false);
            reports::PivotTable table(cfg);
            const auto grid = table.grid();
            const int columns = table.columnCount();
            if (columns != today.month()) {
                qCWarning(lcDashboardReports) << "Native income/expense unexpected columns:" << columns;
                return {};
            }
            QVariantMap month, year, result;
            for (const auto accountType : {eMyMoney::Account::Type::Income, eMyMoney::Account::Type::Expense}) {
                const auto key = MyMoneyAccount::accountTypeToString(accountType);
                if (!grid.contains(key))
                    return {};
                const auto group = grid.value(key);
                const auto totals = group.m_total.value(reports::eActual);
                if (totals.size() < columns)
                    return {};
                MyMoneyMoney monthSum, yearSum, nativeYear;
                for (int col = 0; col < columns; ++col)
                    nativeYear += totals.at(col);
                for (auto inner = group.cbegin(); inner != group.cend(); ++inner) {
                    for (auto row = inner.value().cbegin(); row != inner.value().cend(); ++row) {
                        const auto cells = row.value().value(reports::eActual);
                        const auto id = row.key().id();
                        if (cells.size() < columns || year.contains(id))
                            return {};
                        MyMoneyMoney annual;
                        for (int col = 0; col < columns; ++col)
                            annual += cells.at(col);
                        const MyMoneyMoney monthly(cells.at(columns - 1));
                        monthSum += monthly;
                        yearSum += annual;
                        // PivotTable displays expense rows positive; the dashboard
                        // uses cash-flow signs for its existing category rendering.
                        const auto sign = accountType == eMyMoney::Account::Type::Expense ? MyMoneyMoney::MINUS_ONE : MyMoneyMoney(1, 1);
                        month.insert(id, QVariant::fromValue(monthly * sign));
                        year.insert(id, QVariant::fromValue(annual * sign));
                    }
                }
                if (monthSum != MyMoneyMoney(totals.at(columns - 1)) || yearSum != nativeYear) {
                    qCWarning(lcDashboardReports) << "Native income/expense category totals mismatch:" << key;
                    return {};
                }
                const auto prefix = accountType == eMyMoney::Account::Type::Income ? QStringLiteral("Income") : QStringLiteral("Expenses");
                const auto sign = accountType == eMyMoney::Account::Type::Expense ? MyMoneyMoney::MINUS_ONE : MyMoneyMoney(1, 1);
                result.insert(QStringLiteral("month") + prefix, QVariant::fromValue(monthSum * sign));
                result.insert(QStringLiteral("year") + prefix, QVariant::fromValue(yearSum * sign));
            }
            result.insert(QStringLiteral("monthCategories"), month);
            result.insert(QStringLiteral("yearCategories"), year);
            qCDebug(lcDashboardReports) << "Native income/expense report:" << timer.elapsed() << "ms, columns:" << columns;
            return result;
        } catch (const MyMoneyException&) {
            qCWarning(lcDashboardReports) << "Native income/expense report failed";
            return {};
        }
    }
    default:
        return QVariant();
    }
}

QWidget* ReportsView::netWorthForecast() const
{
    MyMoneyReport reportCfg = MyMoneyReport(eMyMoney::Report::RowType::AssetLiability,
                                            static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                                            eMyMoney::TransactionFilter::Date::UserDefined, // overridden by the setDateFilter() call below
                                            eMyMoney::Report::DetailLevel::Total,
                                            eMyMoney::Report::Origin::Generated,
                                            i18n("Net Worth Forecast"),
                                            i18n("Generated Report"));

    reportCfg.setChartByDefault(true);
    reportCfg.setChartCHGridLines(false);
    reportCfg.setChartSVGridLines(false);
    reportCfg.setChartDataLabels(false);
    reportCfg.setChartType(eMyMoney::Report::ChartType::Line);
    reportCfg.setIncludingSchedules(false);
    reportCfg.addAccountGroup(eMyMoney::Account::Type::Asset);
    reportCfg.addAccountGroup(eMyMoney::Account::Type::Liability);
    reportCfg.setColumnsAreDays(true);
    reportCfg.setConvertCurrency(true);
    reportCfg.setIncludingForecast(true);
    reportCfg.setDateFilter(QDate::currentDate(), QDate::currentDate().addDays(+90));
    reports::PivotTable table(reportCfg, KMyMoneyUtils::forecastConfig());

    auto chartWidget = new reports::KReportChartView(nullptr);

    table.drawChart(*chartWidget);
    return chartWidget;
}

QWidget* ReportsView::netWorthForecast(const QString& arg) const
{
    const QStringList liArgs = arg.split(';');
    if (liArgs.count() != 4)
        return new QWidget();

    eMyMoney::Report::DetailLevel detailLevel[4] = {
        eMyMoney::Report::DetailLevel::All,
        eMyMoney::Report::DetailLevel::Top,
        eMyMoney::Report::DetailLevel::Group,
        eMyMoney::Report::DetailLevel::Total,
    };

    MyMoneyReport reportCfg = MyMoneyReport(eMyMoney::Report::RowType::AssetLiability,
                                            static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                                            eMyMoney::TransactionFilter::Date::UserDefined, // overridden by the setDateFilter() call below
                                            detailLevel[liArgs.at(0).toInt()],
                                            eMyMoney::Report::Origin::Generated,
                                            i18n("Net Worth Forecast"),
                                            i18n("Generated Report"));

    reportCfg.setChartByDefault(true);
    reportCfg.setChartCHGridLines(false);
    reportCfg.setChartSVGridLines(false);
    reportCfg.setChartType(eMyMoney::Report::ChartType::Line);
    reportCfg.setIncludingSchedules(false);
    reportCfg.setColumnsAreDays(true);
    reportCfg.setChartDataLabels(false);
    reportCfg.setConvertCurrency(true);
    reportCfg.setIncludingForecast(true);
    reportCfg.setDateFilter(QDate::currentDate(), QDate::currentDate().addDays(liArgs.at(2).toLongLong()));
    reports::PivotTable table(reportCfg, KMyMoneyUtils::forecastConfig());

    auto forecastChart = new reports::KReportChartView(nullptr);
    forecastChart->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    table.drawChart(*forecastChart);

    // Adjust the size
    forecastChart->resize(liArgs.at(2).toInt() - 10, liArgs.at(3).toInt());
    forecastChart->show();
    forecastChart->update();
    return forecastChart;
}

QString ReportsView::budget() const
{
    const auto file = MyMoneyFile::instance();

    QString html;

    // header
    html +=
        "<table width=\"97%\" align=\"center\" class=\"displayblock\" >"
        "<tr><td class=\"summaryheader\">"
        + i18nc("@title Home page section", "Budget") + "</td></tr>";

    if (file->countBudgets() == 0) {
        html += "<tr><td><table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\" class=\"summarytable\" >";
        html += "<tr>";
        html += QString("<td><center>%1</center></td>").arg(i18n("You have no budgets to display."));
        html += "</tr>";
        html += "</table></td></tr>";
        html += "</table>";
        return html;
    }

    auto prec = MyMoneyMoney::denomToPrec(file->baseCurrency().smallestAccountFraction());
    bool isOverrun = false;
    int i = 0;

    // config report just like "Monthly Budgeted vs Actual
    MyMoneyReport reportCfg = MyMoneyReport(eMyMoney::Report::RowType::BudgetActual,
                                            static_cast<unsigned>(eMyMoney::Report::ColumnType::Months),
                                            eMyMoney::TransactionFilter::Date::CurrentMonth,
                                            eMyMoney::Report::DetailLevel::All,
                                            eMyMoney::Report::Origin::Generated,
                                            i18n("Monthly Budgeted vs. Actual"),
                                            i18n("Generated Report"));

    reportCfg.setBudget("Any", true);

    reports::PivotTable table(reportCfg, KMyMoneyUtils::forecastConfig());

    reports::PivotGrid grid = table.grid();

    // display budget summary
    html += "<tr><td><table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\" class=\"summarytable\" >";
    html += "<tr class=\"itemtitle\">";
    html += "<td class=\"left\" colspan=\"3\">";
    html += i18n("Current Month Summary");
    html += "</td></tr>";
    html += "<tr class=\"item\">";
    html += "<td class=\"right\" width=\"60%\">";
    html += i18n("Budgeted");
    html += "</td>";
    html += "<td class=\"right\" width=\"20%\">";
    html += i18n("Actual");
    html += "</td>";
    html += "<td class=\"right\" width=\"20%\">";
    html += i18n("Difference");
    html += "</td></tr>";

    html += QString("<tr class=\"row-odd\">");

    MyMoneyMoney totalBudgetValue = grid.m_total[reports::eBudget].m_total;
    MyMoneyMoney totalActualValue = grid.m_total[reports::eActual].m_total;
    MyMoneyMoney totalBudgetDiffValue = grid.m_total[reports::eBudgetDiff].m_total;

    QString totalBudgetAmount = totalBudgetValue.formatMoney(file->baseCurrency().tradingSymbol(), prec);
    QString totalActualAmount = totalActualValue.formatMoney(file->baseCurrency().tradingSymbol(), prec);
    QString totalBudgetDiffAmount = totalBudgetDiffValue.formatMoney(file->baseCurrency().tradingSymbol(), prec);

    html += QString("<td class=\"right nowrap\">%1</td>").arg(showColoredAmount(totalBudgetAmount, totalBudgetValue.isNegative()));
    html += QString("<td class=\"right nowrap\">%1</td>").arg(showColoredAmount(totalActualAmount, totalActualValue.isNegative()));
    html += QString("<td class=\"right nowrap\">%1</td>").arg(showColoredAmount(totalBudgetDiffAmount, totalBudgetDiffValue.isNegative()));
    html += "</tr>";
    html += "</table></td></tr>";

    // budget overrun
    html += "<tr class=\"gap\"><td>&nbsp;\n</td></tr>";
    html += "<tr><td><table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\" class=\"summarytable\" >";
    html += "<tr class=\"itemtitle\">";
    html += "<td class=\"left\" colspan=\"4\">";
    html += i18n("Budget Overruns");
    html += "</td></tr>";
    html += "<tr class=\"item\">";
    html += "<td class=\"left\" width=\"40%\">";
    html += i18n("Account");
    html += "</td>";
    html += "<td class=\"right\" width=\"20%\">";
    html += i18n("Budgeted");
    html += "</td>";
    html += "<td class=\"right\" width=\"20%\">";
    html += i18n("Actual");
    html += "</td>";
    html += "<td class=\"right\" width=\"20%\">";
    html += i18n("Difference");
    html += "</td></tr>";

    reports::PivotGrid::iterator it_outergroup = grid.begin();
    const int column = 0;
    while (it_outergroup != grid.end()) {
        i = 0;
        reports::PivotOuterGroup::iterator it_innergroup = (*it_outergroup).begin();
        while (it_innergroup != (*it_outergroup).end()) {
            reports::PivotInnerGroup::iterator it_row = (*it_innergroup).begin();
            while (it_row != (*it_innergroup).end()) {
                // column number is 1 because the report includes only current month
                if (it_row.value()[reports::eBudgetDiff].value(column).isNegative()) {
                    // get report account to get the name later
                    reports::ReportAccount rowname = it_row.key();

                    // write the outergroup if it is the first row of outergroup being shown
                    if (i == 0) {
                        html += "<tr style=\"font-weight:bold;\">";
                        html += QString("<td class=\"left\" colspan=\"4\">%1</td>").arg(MyMoneyAccount::accountTypeToString(rowname.accountType()));
                        html += "</tr>";
                    }
                    html += QString("<tr class=\"row-%1\">").arg(i++ & 0x01 ? "even" : "odd");

                    // get values from grid
                    MyMoneyMoney actualValue = it_row.value()[reports::eActual][column];
                    MyMoneyMoney budgetValue = it_row.value()[reports::eBudget][column];
                    MyMoneyMoney budgetDiffValue = it_row.value()[reports::eBudgetDiff][column];

                    // format amounts
                    QString actualAmount = actualValue.formatMoney(file->baseCurrency().tradingSymbol(), prec);
                    QString budgetAmount = budgetValue.formatMoney(file->baseCurrency().tradingSymbol(), prec);
                    QString budgetDiffAmount = budgetDiffValue.formatMoney(file->baseCurrency().tradingSymbol(), prec);

                    // account name
                    html += QString("<td>") + link(VIEW_LEDGER, QString("?id=%1").arg(rowname.id()), QString()) + rowname.name() + linkend() + "</td>";

                    // show amounts
                    html += QString("<td class=\"right nowrap\">%1</td>").arg(showColoredAmount(budgetAmount, budgetValue.isNegative()));
                    html += QString("<td class=\"right nowrap\">%1</td>").arg(showColoredAmount(actualAmount, actualValue.isNegative()));
                    html += QString("<td class=\"right nowrap\">%1</td>").arg(showColoredAmount(budgetDiffAmount, budgetDiffValue.isNegative()));
                    html += "</tr>";

                    // set the flag that there are overruns
                    isOverrun = true;
                }
                ++it_row;
            }
            ++it_innergroup;
        }
        ++it_outergroup;
    }

    // if no negative differences are found, then inform that
    if (isOverrun == false) {
        html += QString::fromLatin1("<tr class=\"row-%1\" style=\"font-weight:bold;\">").arg(((i++ & 1) == 1) ? QLatin1String("even") : QLatin1String("odd"));
        html += QString::fromLatin1("<td class=\"center\" colspan=\"4\">%1</td>").arg(i18n("No Budget Categories have been overrun"));
        html += "</tr>";
    }
    html += "</table></td></tr>";
    html += "</table>";
    return html;
}

QString ReportsView::showColoredAmount(const QString& amount, bool isNegative) const
{
    if (isNegative) {
        // if negative, get the settings for negative numbers
        return QString("<font color=\"%1\">%2</font>").arg(KMyMoneySettings::schemeColor(SchemeColor::Negative).name(), amount);
    }

    // if positive, return the same string
    return amount;
}

QString ReportsView::link(const QString& view, const QString& query, const QString& _title) const
{
    QString titlePart;
    QString title(_title);
    if (!title.isEmpty())
        titlePart = QString(" title=\"%1\"").arg(title.replace(QLatin1Char(' '), "&nbsp;"));

    return QString("<a href=\"/%1%2\"%3>").arg(view, query, titlePart);
}

QString ReportsView::linkend() const
{
    return QStringLiteral("</a>");
}

K_PLUGIN_CLASS_WITH_JSON(ReportsView, "reportsview.json")

#include "reportsview.moc"
