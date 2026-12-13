/*
    SPDX-FileCopyrightText: 2023 Thomas Baumgart <tbaumgart@kde.org>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ksettingsonlinequotes.h"

// ----------------------------------------------------------------------------
// QT Includes

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QIcon>
#include <QLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTimeEdit>

// ----------------------------------------------------------------------------
// KDE Includes

#include <KConfig>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSharedConfig>

// ----------------------------------------------------------------------------
// Project Includes

#include "ui_ksettingsonlinequotes.h"

#include <alkimia/alkonlinequotesource.h>
#include <alkimia/alkonlinequotesprofile.h>
#include <alkimia/alkonlinequoteswidget.h>

#include "icons.h"
#include "kmmonlinequotesprofilemanager.h"
#include "mymoneyexception.h"
#include "mymoneyfile.h"
#include "mymoneysecurity.h"
#include "widgethintframe.h"

#include "kmmyesno.h"

using namespace Icons;

namespace {
// Returns what is wrong with the list of preferred currency pairs, an empty text if it can be used.
QString preferredPairsProblem(const QString& text)
{
    static const QRegularExpression separators(QStringLiteral("[,;\\s]+"));
    static const QRegularExpression pairExp(QStringLiteral("^([^>]+)>([^>]+)$"));
    const auto file = MyMoneyFile::instance();
    const auto pairTexts = text.split(separators, Qt::SkipEmptyParts);
    for (const auto& pairText : pairTexts) {
        const auto match = pairExp.match(pairText);
        if (!match.hasMatch()) {
            return i18nc("@info:tooltip", "'%1' is not a currency pair. Enter pairs like USD>EUR, separated by commas.", pairText);
        }
        const auto from = match.captured(1).toUpper();
        const auto to = match.captured(2).toUpper();
        if (from == to) {
            return i18nc("@info:tooltip", "'%1' needs two different currencies.", pairText);
        }
        for (const auto& id : {from, to}) {
            try {
                if (!file->currency(id).isCurrency()) {
                    return i18nc("@info:tooltip", "%1 is not a currency.", id);
                }
            } catch (const MyMoneyException&) {
                return i18nc("@info:tooltip", "The currency %1 does not exist in this file.", id);
            }
        }
    }
    return QString();
}
} // namespace

class KSettingsOnlineQuotesPrivate
{
    Q_DISABLE_COPY(KSettingsOnlineQuotesPrivate)

public:
    KSettingsOnlineQuotesPrivate()
        : ui(new Ui::KSettingsOnlineQuotes)
        , m_quotesWidgetContainer(nullptr)
    {
    }

    ~KSettingsOnlineQuotesPrivate()
    {
        delete m_quotesWidgetContainer;
        delete ui;
    }

    Ui::KSettingsOnlineQuotes* ui;

    AlkOnlineQuotesWidget* m_quotesWidgetContainer;
    QWidget* m_quotesWidget;
    QWidget* m_detailsWidget;
    QPushButton* m_acceptButton;
    QWidget* m_autoUpdateWidget;
};

KSettingsOnlineQuotes::KSettingsOnlineQuotes(QWidget* parent)
    : QWidget(parent)
    , d_ptr(new KSettingsOnlineQuotesPrivate)
{
    Q_D(KSettingsOnlineQuotes);

    // initialize if it does not yet exist
    KMMOnlineQuotesProfileManager::instance();

    d->m_quotesWidgetContainer = new AlkOnlineQuotesWidget;

    auto layout = new QVBoxLayout(this);
    d->m_quotesWidget = d->m_quotesWidgetContainer->onlineQuotesWidget();
    d->m_detailsWidget = d->m_quotesWidgetContainer->quoteDetailsWidget();
    layout->addWidget(d->m_quotesWidget);
    layout->addWidget(d->m_detailsWidget);

    // the object name binds the check box to the setting of the same name
    auto autoUpdatePrices = new QCheckBox(i18nc("@option:check", "Update prices automatically once a day"), this);
    autoUpdatePrices->setObjectName(QStringLiteral("kcfg_AutoUpdatePrices"));
    autoUpdatePrices->setToolTip(i18nc("@info:tooltip",
                                       "Updates the prices of all securities and currencies that have an online source once a day, while KMyMoney is open. "
                                       "The prices are stored in the file, which then needs to be saved."));
    layout->addWidget(autoUpdatePrices);

    // the settings below only matter for the automatic update
    d->m_autoUpdateWidget = new QWidget(this);
    auto officialLayout = new QFormLayout(d->m_autoUpdateWidget);
    officialLayout->setContentsMargins(0, 0, 0, 0);
    auto officialSource = new QComboBox(d->m_autoUpdateWidget);
    officialSource->setObjectName(QStringLiteral("kcfg_OfficialPriceSource"));
    // the setting is the name of the source, an empty one stands for none
    officialSource->setProperty("kcfg_property", QByteArray("currentText"));
    officialSource->addItem(QString());
    officialSource->addItems(KMMOnlineQuotesProfileManager::instance().profile(QStringLiteral("kmymoney5"))->quoteSources());
    officialSource->setToolTip(i18nc("@info:tooltip",
                                     "The exchange rates of this source, for example those of a central bank, replace the rates other online sources "
                                     "delivered for the same day. Prices entered by hand are not changed. Leave empty if no source prevails."));
    officialLayout->addRow(i18nc("@label:listbox", "Official source for exchange rates:"), officialSource);

    auto officialTime = new QTimeEdit(d->m_autoUpdateWidget);
    officialTime->setObjectName(QStringLiteral("kcfg_OfficialPriceTime"));
    officialTime->setProperty("kcfg_property", QByteArray("dateTime"));
    officialTime->setDisplayFormat(QStringLiteral("HH:mm"));
    officialTime->setToolTip(i18nc("@info:tooltip",
                                   "The automatic price update asks the official source once a day after this time, "
                                   "in the local time of this computer. Choose a time after the source has published the rates of the day."));
    officialLayout->addRow(i18nc("@label:spinbox", "Time of the official rate update:"), officialTime);
    layout->addWidget(d->m_autoUpdateWidget);
    connect(autoUpdatePrices, &QCheckBox::toggled, d->m_autoUpdateWidget, &QWidget::setEnabled);
    d->m_autoUpdateWidget->setEnabled(autoUpdatePrices->isChecked());

    auto preferredPairsWidget = new QWidget(this);
    d->ui->setupUi(preferredPairsWidget);
    layout->addWidget(preferredPairsWidget);

    // the list is only accepted if it can be used, the hint frame tells what is wrong
    auto frameCollection = new WidgetHintFrameCollection(this);
    frameCollection->addFrame(new WidgetHintFrame(d->ui->m_preferredPairs));
    connect(frameCollection, &WidgetHintFrameCollection::inputIsValid, this, &KSettingsOnlineQuotes::haveValidInput);
    loadPreferredPairs();
    connect(d->ui->m_preferredPairs, &QLineEdit::textEdited, this, [&]() {
        Q_EMIT settingsChanged(true);
        validatePreferredPairs();
    });

    d->m_acceptButton = d->m_detailsWidget->findChild<QPushButton*>();
    connect(d->m_acceptButton, &QPushButton::clicked, this, [&]() {
        Q_EMIT settingsChanged(true);
    });
    setLayout(layout);
}

KSettingsOnlineQuotes::~KSettingsOnlineQuotes()
{
    Q_D(KSettingsOnlineQuotes);
    delete d;
}

void KSettingsOnlineQuotes::loadPreferredPairs()
{
    Q_D(KSettingsOnlineQuotes);
    // the list belongs to the data file
    d->ui->m_preferredPairs->setText(MyMoneyFile::instance()->preferredPricePairsText());
    validatePreferredPairs();
}

void KSettingsOnlineQuotes::validatePreferredPairs()
{
    Q_D(KSettingsOnlineQuotes);
    const auto edit = d->ui->m_preferredPairs;
    const auto problem = preferredPairsProblem(edit->text());
    WidgetHintFrame::hide(edit, QString());
    if (!problem.isEmpty()) {
        WidgetHintFrame::show(edit, problem);
    }
}

void KSettingsOnlineQuotes::savePreferredPairs()
{
    Q_D(KSettingsOnlineQuotes);
    const auto file = MyMoneyFile::instance();
    if (d->ui->m_preferredPairs->text().trimmed() == file->preferredPricePairsText()) {
        return;
    }
    try {
        MyMoneyFileTransaction ft;
        file->setPreferredPricePairsText(d->ui->m_preferredPairs->text());
        ft.commit();
    } catch (const MyMoneyException& e) {
        KMessageBox::error(this, i18n("Unable to store the preferred currency pairs: %1", QString::fromUtf8(e.what())));
    }
}

void KSettingsOnlineQuotes::saveSettings()
{
    Q_D(KSettingsOnlineQuotes);
    savePreferredPairs();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    d->m_acceptButton->animateClick(1); // a very short click (1ms)
#else
    d->m_acceptButton->animateClick();
#endif
}

void KSettingsOnlineQuotes::resetSettings()
{
    Q_D(KSettingsOnlineQuotes);
    loadPreferredPairs();
    d->m_quotesWidgetContainer->resetConfig();
}

#if 0
void KSettingsOnlineQuotes::slotDumpCSVProfile()
{
    // Not sure what this was used for, but it is a no-go
    // to base functions in the core system on code that
    // is provided by a plugin. I leave the implementation
    // here for reference in case this needs to be ported.
    //
    // ipwizard 2023-09-16

    Q_D(KSettingsOnlineQuotes);
    KSharedConfigPtr config = CSVImporterCore::configFile();
    PricesProfile profile;
    profile.m_profileName = d->m_currentItem.m_name;
    profile.m_profileType = Profile::StockPrices;
    bool profileExists = false;
    bool writeProfile = true;

    if (profile.readSettings(config))
        profileExists = true;
    else {
        profile.m_profileType = Profile::CurrencyPrices;
        if (profile.readSettings(config))
            profileExists = true;
    }

    if (profileExists)
        writeProfile = (KMessageBox::questionTwoActionsCancel(this,
                                                              i18n("CSV profile <b>%1</b> already exists.<br>"
                                                                   "Do you want to overwrite it?",
                                                                   d->m_currentItem.m_name),
                                                              i18n("CSV Profile Already Exists"),
                                                              KMMYesNo::yes(),
                                                              KMMYesNo::no())
                                == KMessageBox::PrimaryAction
                            ? true
                            : false);

    if (writeProfile) {
        QMap<QString, PricesProfile> quoteSources = WebPriceQuote::defaultCSVQuoteSources();
        profile = quoteSources.value(d->m_currentItem.m_name);
        if (profile.m_profileName.compare(d->m_currentItem.m_name, Qt::CaseInsensitive) == 0) {
            profile.writeSettings(config);
            CSVImporterCore::profilesAction(profile.type(), ProfileAction::Add, profile.m_profileName, profile.m_profileName);
        }
    }
    CSVImporterCore::profilesAction(profile.type(), ProfileAction::UpdateLastUsed, profile.m_profileName, profile.m_profileName);
}
#endif
