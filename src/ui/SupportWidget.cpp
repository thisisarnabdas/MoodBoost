// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/SupportWidget.h"

#include <QDesktopServices>
#include <QFile>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>

namespace moodboost {

namespace {

struct HelplineServiceInfo {
    QString name;
    QString phone;
    QString sms;
    QString hours;
    QString url;
};

struct HelplineCountryInfo {
    QString code;
    QString name;
    QString emergency;
    QVector<HelplineServiceInfo> services;
};

QVector<HelplineCountryInfo> loadHelplinesJson(QString* fallbackUrlOut, QString* fallbackLabelOut)
{
    QVector<HelplineCountryInfo> countries;
    QFile file(QStringLiteral(":/content/helplines.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return countries;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return countries;
    }
    const QJsonObject root = doc.object();
    if (fallbackUrlOut) {
        *fallbackUrlOut = root.value(QStringLiteral("fallback_url")).toString(QStringLiteral("https://findahelpline.com/"));
    }
    if (fallbackLabelOut) {
        *fallbackLabelOut = root.value(QStringLiteral("fallback_label")).toString(QStringLiteral("Find A Helpline — Global Crisis Directory"));
    }

    const QJsonArray arr = root.value(QStringLiteral("countries")).toArray();
    for (const QJsonValue& val : arr) {
        const QJsonObject obj = val.toObject();
        HelplineCountryInfo info;
        info.code = obj.value(QStringLiteral("code")).toString();
        info.name = obj.value(QStringLiteral("name")).toString();
        info.emergency = obj.value(QStringLiteral("emergency")).toString();
        const QJsonArray sArr = obj.value(QStringLiteral("services")).toArray();
        for (const QJsonValue& sv : sArr) {
            const QJsonObject so = sv.toObject();
            HelplineServiceInfo svc;
            svc.name = so.value(QStringLiteral("name")).toString();
            svc.phone = so.value(QStringLiteral("phone")).toString();
            svc.sms = so.value(QStringLiteral("sms")).toString();
            svc.hours = so.value(QStringLiteral("hours")).toString();
            svc.url = so.value(QStringLiteral("url")).toString();
            info.services.append(svc);
        }
        countries.append(info);
    }
    return countries;
}

} // namespace

SupportWidget::SupportWidget(SettingsRepository* settingsRepo, QWidget* parent)
    : QWidget(parent)
    , m_settingsRepo(settingsRepo)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 16);
    root->setSpacing(14);

    auto* disclaimerBanner = new QFrame(this);
    disclaimerBanner->setObjectName(QStringLiteral("BannerWarning"));
    auto* discLayout = new QVBoxLayout(disclaimerBanner);
    discLayout->setContentsMargins(16, 12, 16, 12);
    auto* discLabel = new QLabel(
        tr("MoodBoost is not a medical or emergency service. If you are in danger or thinking about harming yourself, contact local emergency services now."),
        disclaimerBanner);
    discLabel->setWordWrap(true);
    QFont df = discLabel->font();
    df.setBold(true);
    discLabel->setFont(df);
    discLayout->addWidget(discLabel);
    root->addWidget(disclaimerBanner);

    const auto countries = loadHelplinesJson(&m_fallbackUrl, &m_fallbackLabel);

    auto* selectorRow = new QHBoxLayout();
    selectorRow->setSpacing(12);
    auto* regionLbl = new QLabel(tr("Country / Region:"), this);
    regionLbl->setProperty("role", QStringLiteral("sectionLabel"));
    selectorRow->addWidget(regionLbl);
    m_countryCombo = new QComboBox(this);
    m_countryCombo->setAccessibleName(tr("Select country for crisis helplines"));
    for (const auto& c : countries) {
        m_countryCombo->addItem(QStringLiteral("%1 (%2)").arg(c.name, c.code), c.code);
    }
    selectorRow->addWidget(m_countryCombo, 1);
    root->addLayout(selectorRow);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    m_cardsContainer = new QWidget(scrollArea);
    m_cardsContainer->setObjectName(QStringLiteral("ScrollCanvas"));
    m_cardsLayout = new QVBoxLayout(m_cardsContainer);
    m_cardsLayout->setContentsMargins(2, 4, 6, 4);
    m_cardsLayout->setSpacing(12);
    scrollArea->setWidget(m_cardsContainer);
    root->addWidget(scrollArea, 1);

    auto* fallbackBtn = new QPushButton(
        m_fallbackLabel.isEmpty() ? tr("Find A Helpline — Global Crisis Directory") : m_fallbackLabel,
        this);
    fallbackBtn->setProperty("primary", true);
    fallbackBtn->setAccessibleName(tr("Open global helpline directory in browser"));
    root->addWidget(fallbackBtn);

    connect(m_countryCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index >= 0) {
            populateCards(m_countryCombo->itemData(index).toString());
        }
    });
    connect(fallbackBtn, &QPushButton::clicked, this, [this]() {
        if (!m_fallbackUrl.isEmpty()) {
            QDesktopServices::openUrl(QUrl(m_fallbackUrl));
        }
    });

    refreshForCountry();
}

void SupportWidget::refreshForCountry(const QString& countryCode)
{
    QString code = countryCode.trimmed().toUpper();
    if (code.isEmpty() && m_settingsRepo) {
        code = m_settingsRepo->helplineCountry().trimmed().toUpper();
    }
    if (code.isEmpty()) {
        code = QStringLiteral("US");
    }

    int idx = m_countryCombo->findData(code);
    if (idx < 0) {
        idx = m_countryCombo->findData(QStringLiteral("INTL"));
    }
    if (idx >= 0) {
        m_countryCombo->setCurrentIndex(idx);
        populateCards(m_countryCombo->itemData(idx).toString());
    }
}

void SupportWidget::populateCards(const QString& countryCode)
{
    while (QLayoutItem* item = m_cardsLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    const auto countries = loadHelplinesJson(nullptr, nullptr);
    const HelplineCountryInfo* match = nullptr;
    for (const auto& c : countries) {
        if (c.code.compare(countryCode, Qt::CaseInsensitive) == 0) {
            match = &c;
            break;
        }
    }

    if (!match) {
        auto* emptyLbl = new QLabel(tr("No local entries listed. Use the global helpline directory below."), m_cardsContainer);
        emptyLbl->setWordWrap(true);
        m_cardsLayout->addWidget(emptyLbl);
        m_cardsLayout->addStretch(1);
        return;
    }

    if (!match->emergency.isEmpty()) {
        auto* emergBanner = new QFrame(m_cardsContainer);
        emergBanner->setObjectName(QStringLiteral("BannerSupport"));
        auto* el = new QHBoxLayout(emergBanner);
        el->setContentsMargins(12, 10, 12, 10);
        auto* lbl = new QLabel(
            tr("Emergency Services (%1): Call %2").arg(match->name, match->emergency),
            emergBanner);
        QFont f = lbl->font();
        f.setBold(true);
        lbl->setFont(f);
        el->addWidget(lbl);
        m_cardsLayout->addWidget(emergBanner);
    }

    for (const auto& svc : match->services) {
        auto* card = new QFrame(m_cardsContainer);
        card->setProperty("card", true);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        cl->setSpacing(6);

        auto* nameLbl = new QLabel(svc.name, card);
        QFont nf = nameLbl->font();
        nf.setPointSize(11);
        nf.setBold(true);
        nameLbl->setFont(nf);
        cl->addWidget(nameLbl);

        if (!svc.phone.isEmpty()) {
            auto* phoneLbl = new QLabel(tr("Phone: %1").arg(svc.phone), card);
            phoneLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            cl->addWidget(phoneLbl);
        }
        if (!svc.sms.isEmpty()) {
            auto* smsLbl = new QLabel(tr("Text / Chat: %1").arg(svc.sms), card);
            smsLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            cl->addWidget(smsLbl);
        }
        if (!svc.hours.isEmpty()) {
            cl->addWidget(new QLabel(tr("Hours: %1").arg(svc.hours), card));
        }

        if (!svc.url.isEmpty()) {
            auto* linkBtn = new QPushButton(tr("Open Website"), card);
            linkBtn->setAccessibleName(tr("Open %1 website").arg(svc.name));
            const QString urlStr = svc.url;
            connect(linkBtn, &QPushButton::clicked, this, [urlStr]() {
                QDesktopServices::openUrl(QUrl(urlStr));
            });
            cl->addWidget(linkBtn, 0, Qt::AlignLeft);
        }

        m_cardsLayout->addWidget(card);
    }

    m_cardsLayout->addStretch(1);
}

} // namespace moodboost
