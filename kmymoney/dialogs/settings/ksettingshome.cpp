/*
    SPDX-FileCopyrightText: 2005-2018 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-FileCopyrightText: 2017 Łukasz Wojniłowicz <lukasz.wojnilowicz@gmail.com>
    SPDX-FileCopyrightText: 2026 Roger Collin
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ksettingshome.h"

#include <algorithm>
#include <utility>

// ----------------------------------------------------------------------------
// QT Includes

#include <QIcon>
#include <QPushButton>
#include <QSet>
#include <QStringList>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KLocalizedString>

// ----------------------------------------------------------------------------
// Project Includes

#include "ui_ksettingshome.h"

#include "icons/icons.h"
#include "kmymoney/kmymoneyutils.h"
#include "kmymoneyplugin.h"
#include "kmymoneysettings.h"

using namespace Icons;

class KSettingsHomePrivate
{
    Q_DISABLE_COPY(KSettingsHomePrivate)

public:
    KSettingsHomePrivate()
        : ui(new Ui::KSettingsHome)
        , m_noNeedToUpdateList(false)
    {
    }

    ~KSettingsHomePrivate()
    {
        delete ui;
    }

    Ui::KSettingsHome* ui;
    bool m_noNeedToUpdateList;
};

KSettingsHome::KSettingsHome(QWidget* parent)
    : QWidget(parent)
    , d_ptr(new KSettingsHomePrivate)
{
    Q_D(KSettingsHome);
    d->ui->setupUi(this);
    d->ui->m_homePageList->setSortingEnabled(false);

    d->ui->m_upButton->setIcon(Icons::get(Icon::ArrowUp));
    d->ui->m_downButton->setIcon(Icons::get(Icon::ArrowDown));

    d->ui->m_upButton->setEnabled(false);
    d->ui->m_downButton->setEnabled(false);

    // connect this, so that the list gets loaded once the edit field is filled
    connect(d->ui->kcfg_ItemList, &QLineEdit::textChanged, this, &KSettingsHome::slotLoadItems);

    connect(d->ui->m_homePageList, &QListWidget::itemSelectionChanged, this, &KSettingsHome::slotSelectHomePageItem);
    connect(d->ui->m_homePageList, &QAbstractItemView::clicked, this, &KSettingsHome::slotUpdateItemList);

    connect(d->ui->m_upButton, &QAbstractButton::clicked, this, &KSettingsHome::slotMoveUp);
    connect(d->ui->m_downButton, &QAbstractButton::clicked, this, &KSettingsHome::slotMoveDown);

    connect(d->ui->kcfg_HideZeroBalanceAccountsHome, &QCheckBox::stateChanged, this, [&](int state) {
        hideZeroBalanceAccountsHomeChanged(state == Qt::Checked);
    });

    // Don't show it to the user, we only need it to load and save the settings
    d->ui->kcfg_ItemList->hide();
}

KSettingsHome::~KSettingsHome()
{
    Q_D(KSettingsHome);
    delete d;
}

void KSettingsHome::setHideZeroBalanceAccountsHome(bool state)
{
    Q_D(KSettingsHome);
    if (d->ui->kcfg_HideZeroBalanceAccountsHome->isChecked() != state) {
        d->ui->kcfg_HideZeroBalanceAccountsHome->setChecked(state);
    }
}

void KSettingsHome::slotLoadItems()
{
    Q_D(KSettingsHome);
    if (d->m_noNeedToUpdateList)
        return;

    QStringList list = KMyMoneySettings::listOfItems();
    d->ui->m_homePageList->clear();
    QListWidgetItem* sel = nullptr;
    QSet<QString> listedPluginItems;

    auto addItem = [&](const QString& key, const QString& name, bool enabled) {
        auto item = new QListWidgetItem(name, d->ui->m_homePageList);
        item->setData(Qt::UserRole, key);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
        if (sel == nullptr)
            sel = item;
    };

    for (const auto& entry : std::as_const(list)) {
        const bool enabled = !entry.startsWith(QLatin1Char('-'));
        const QString key = enabled ? entry : entry.mid(1);

        if (key.startsWith(QLatin1String("plugin:"))) {
            const auto parts = key.split(QLatin1Char(':'));
            if (parts.size() != 3)
                continue;

            const auto plugin = pPlugins.homePage.value(parts.at(1), nullptr);
            if (!plugin)
                continue;

            const auto pluginItems = plugin->homePageItems();
            const auto found = std::find_if(pluginItems.cbegin(), pluginItems.cend(), [&](const auto& item) {
                return item.id == parts.at(2);
            });
            if (found == pluginItems.cend())
                continue;

            addItem(key, found->name, enabled);
            listedPluginItems.insert(key);
            continue;
        }

        int idx = key.toInt();
        // skip over unknown item entries
        if (idx == 0)
            continue;

        // "Forecast (history)" is currently unused (s.a. KHomeViewPrivate::loadView()
        // and KMyMoneyUtils::homePageItems so we don't present it to the user.
        // We cannot remove it since the settings value is the index into the list.
        if (idx == 7)
            continue;

        addItem(QString::number(idx), KMyMoneyUtils::homePageItemToString(idx), enabled);
    }

    // Newly enabled plugins append their Home items without changing the
    // user's existing section order. The user explicitly chooses whether a
    // newly available section is displayed.
    for (auto pluginIt = pPlugins.homePage.cbegin(); pluginIt != pPlugins.homePage.cend(); ++pluginIt) {
        for (const auto& pluginItem : pluginIt.value()->homePageItems()) {
            const QString key = QStringLiteral("plugin:%1:%2").arg(pluginIt.key(), pluginItem.id);
            if (!listedPluginItems.contains(key))
                addItem(key, pluginItem.name, false);
        }
    }

    if (sel) {
        d->ui->m_homePageList->setCurrentItem(sel);
        slotSelectHomePageItem();
    }
}

void KSettingsHome::slotUpdateItemList()
{
    Q_D(KSettingsHome);
    QStringList entries;

    for (int row = 0; row < d->ui->m_homePageList->count(); ++row) {
        const auto item = d->ui->m_homePageList->item(row);
        QString key = item->data(Qt::UserRole).toString();
        if (item->checkState() == Qt::Unchecked)
            key.prepend(QLatin1Char('-'));
        entries.append(key);
    }

    // don't update the list
    d->m_noNeedToUpdateList = true;
    d->ui->kcfg_ItemList->setText(entries.join(QLatin1Char(',')));
    d->m_noNeedToUpdateList = false;
}

void KSettingsHome::slotSelectHomePageItem()
{
    Q_D(KSettingsHome);
    auto item = d->ui->m_homePageList->currentItem();
    d->ui->m_upButton->setEnabled(d->ui->m_homePageList->item(0) != item);
    d->ui->m_downButton->setEnabled(d->ui->m_homePageList->count() > (d->ui->m_homePageList->row(item) + 1));
}

void KSettingsHome::slotMoveUp()
{
    Q_D(KSettingsHome);
    auto item = d->ui->m_homePageList->currentItem();
    auto prev = d->ui->m_homePageList->item(d->ui->m_homePageList->row(item) - 1);
    int prevRow = d->ui->m_homePageList->row(prev);
    if (prev) {
        d->ui->m_homePageList->takeItem(d->ui->m_homePageList->row(item));
        d->ui->m_homePageList->insertItem(prevRow, item);
        d->ui->m_homePageList->setCurrentRow(d->ui->m_homePageList->row(item));
        slotSelectHomePageItem();
        slotUpdateItemList();
    }
}

void KSettingsHome::slotMoveDown()
{
    Q_D(KSettingsHome);
    auto item = d->ui->m_homePageList->currentItem();
    auto next = d->ui->m_homePageList->item(d->ui->m_homePageList->row(item) + 1);
    int nextRow = d->ui->m_homePageList->row(next);
    if (next) {
        d->ui->m_homePageList->takeItem(d->ui->m_homePageList->row(item));
        d->ui->m_homePageList->insertItem(nextRow, item);
        d->ui->m_homePageList->setCurrentRow(d->ui->m_homePageList->row(item));
        slotSelectHomePageItem();
        slotUpdateItemList();
    }
}
