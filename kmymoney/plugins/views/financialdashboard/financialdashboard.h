/*
    SPDX-FileCopyrightText: 2026 Roger Collin
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef FINANCIALDASHBOARD_H
#define FINANCIALDASHBOARD_H

#include <QDate>
#include <QPointer>
#include <QVariant>

#include <utility>

#include "kmymoneyplugin.h"

class DashboardAccountScroll;

class FinancialDashboard : public KMyMoneyPlugin::Plugin,
                           public KMyMoneyPlugin::HomePagePlugin
{
    Q_OBJECT
    Q_INTERFACES(KMyMoneyPlugin::HomePagePlugin)

public:
    explicit FinancialDashboard(QObject* parent,
                                const KPluginMetaData& metaData,
                                const QVariantList& args);

    void plug(KXMLGUIFactory* guiFactory) final override;
    void unplug() final override;

    QList<KMyMoneyPlugin::HomePageItem> homePageItems() const final override;
    QString renderHomePageItem(const QString& itemId,
                               const QVariantMap& arguments) final override;

private:
    QString renderDashboard(const QVariantMap& arguments);
    void invalidateReportCache();
    std::pair<QVariantMap, QVariantMap> nativeReports(const QDate& today, const QString& currencyId);

    QPointer<QObject> m_reportCacheProvider;
    QVariantList m_reportCacheKey;
    QVariantMap m_cachedNetWorth;
    QVariantMap m_cachedIncomeExpense;
    quint64 m_reportCacheGeneration = 0;

    DashboardAccountScroll* m_accountScroll = nullptr;
    DashboardAccountScroll* m_categoryScroll = nullptr;
};

#endif
