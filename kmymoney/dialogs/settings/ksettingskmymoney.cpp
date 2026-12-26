/*
    SPDX-FileCopyrightText: 2014-2016 Christian Dávid <christian-david@web.de>
    SPDX-FileCopyrightText: 2017-2018 Łukasz Wojniłowicz <lukasz.wojnilowicz@gmail.com>
    SPDX-FileCopyrightText: 2026      Thomas Baumgart <tbaumgart@kde.org>
    SPDX-FileCopyrightText: 2026 Roger Collin
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ksettingskmymoney.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QPushButton>
#include <QShowEvent>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

// ----------------------------------------------------------------------------
// Project Includes

#include "kguiutils.h"
#include "ksettingscolors.h"
#include "ksettingsfonts.h"
#include "ksettingsgeneral.h"
#include "ksettingshome.h"
#include "ksettingsicons.h"
#include "ksettingsonlinequotes.h"
#include "ksettingsplugins.h"
#include "ksettingsregister.h"
#include "ksettingsschedules.h"

#include "icons.h"

using namespace Icons;

KSettingsKMyMoney::KSettingsKMyMoney(QWidget* parent, const QString& name, KCoreConfigSkeleton* config)
    : KConfigDialog(parent, name, config)
{
    // create the pages ...
    const auto generalPage = new KSettingsGeneral();
    const auto registerPage = new KSettingsRegister();
    const auto homePage = new KSettingsHome();
    const auto schedulesPage = new KSettingsSchedules();
    const auto colorsPage = new KSettingsColors();
    const auto fontsPage = new KSettingsFonts();
    const auto iconsPage = new KSettingsIcons();
    const auto onlineQuotesPage = new KSettingsOnlineQuotes();
    const auto pluginsPage = new KSettingsPlugins();

    addPage(generalPage, i18nc("General settings", "General"), Icons::get(Icon::PreferencesGeneral).name());
    addPage(homePage, i18n("Home"), Icons::get(Icon::Home).name());
    addPage(registerPage, i18nc("Ledger view settings", "Ledger"), Icons::get(Icon::Ledgers).name());
    // the icon list shows the name on two lines by means of a line separator,
    // but the page header shall keep it on a single line
    const auto schedulesName = i18nc("@title Page name for schedules view", "Scheduled\ntransactions");
    addPage(schedulesPage,
            QString(schedulesName).replace(QLatin1Char('\n'), QString::fromUtf8("\xe2\x80\xa8")),
            Icons::get(Icon::Schedule).name(),
            QString(schedulesName).replace(QLatin1Char('\n'), QStringLiteral(" ")));
    addPage(onlineQuotesPage, i18n("Online Quotes"), Icons::get(Icon::PreferencesNetwork).name());
    addPage(colorsPage, i18n("Colors"), Icons::get(Icon::PreferencesColors).name());
    addPage(fontsPage, i18n("Fonts"), Icons::get(Icon::PreferencesFonts).name());
#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
    addPage(iconsPage, i18n("Icons"), Icons::get(Icon::PreferencesIcons).name());
#endif
    addPage(pluginsPage, i18n("Plugins"), Icons::get(Icon::PreferencesPlugins).name(), QString(), false);

    setHelp("details.settings", "kmymoney");

    connect(this, &KConfigDialog::rejected, schedulesPage, &KSettingsSchedules::slotResetRegion);
    connect(this, &KConfigDialog::rejected, iconsPage, &KSettingsIcons::slotResetTheme);

    auto defaultButton = button(QDialogButtonBox::RestoreDefaults);
    auto applyButton = button(QDialogButtonBox::Apply);
    auto cancelButton = button(QDialogButtonBox::Cancel);

    connect(this, &KConfigDialog::accepted, pluginsPage, &KSettingsPlugins::slotSavePluginConfiguration);
    connect(applyButton, &QPushButton::clicked, pluginsPage, &KSettingsPlugins::slotSavePluginConfiguration);
    connect(defaultButton, &QPushButton::clicked, pluginsPage, &KSettingsPlugins::slotResetToDefaults);

    connect(this, &KConfigDialog::accepted, onlineQuotesPage, &KSettingsOnlineQuotes::saveSettings);
    connect(applyButton, &QPushButton::clicked, onlineQuotesPage, &KSettingsOnlineQuotes::saveSettings);
    connect(cancelButton, &QPushButton::clicked, onlineQuotesPage, &KSettingsOnlineQuotes::resetSettings);
    connect(defaultButton, &QPushButton::clicked, onlineQuotesPage, &KSettingsOnlineQuotes::resetSettings);
    connect(onlineQuotesPage, &KSettingsOnlineQuotes::settingsChanged, applyButton, &QPushButton::setEnabled);

    connect(pluginsPage, &KSettingsPlugins::changed, this, &KSettingsKMyMoney::slotPluginsChanged);
    connect(pluginsPage, &KSettingsPlugins::settingsChanged, this, &KConfigDialog::settingsChanged);
    connect(pluginsPage, &KSettingsPlugins::settingsChanged, homePage, &KSettingsHome::slotLoadItems);
    connect(generalPage, &KSettingsGeneral::haveValidInput, this, &KSettingsKMyMoney::slotEnableFinishButton);
    connect(onlineQuotesPage, &KSettingsOnlineQuotes::haveValidInput, this, &KSettingsKMyMoney::slotEnableFinishButtonQuotes);

    // make sure both HideZeroBalanceAccountsHome checkboxes sync each other
    connect(generalPage, &KSettingsGeneral::hideZeroBalanceAccountsHomeChanged, homePage, &KSettingsHome::setHideZeroBalanceAccountsHome);
    connect(homePage, &KSettingsHome::hideZeroBalanceAccountsHomeChanged, generalPage, &KSettingsGeneral::setHideZeroBalanceAccountsHome);

    KGuiUtils::keepDialogSize(this);
}

void KSettingsKMyMoney::slotEnableFinishButton(bool enable)
{
    m_generalInputValid = enable;
    updateFinishButtons();
}

void KSettingsKMyMoney::slotEnableFinishButtonQuotes(bool enable)
{
    m_quotesInputValid = enable;
    updateFinishButtons();
}

void KSettingsKMyMoney::updateFinishButtons()
{
    const auto enable = m_generalInputValid && m_quotesInputValid;
    auto b = button(QDialogButtonBox::Apply);
    b->setEnabled(enable);
    b = button(QDialogButtonBox::Ok);
    b->setEnabled(enable);
}

void KSettingsKMyMoney::slotPluginsChanged(bool changed)
{
    auto applyButton = button(QDialogButtonBox::Apply);
    applyButton->setEnabled(changed);
}
