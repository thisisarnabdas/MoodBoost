// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/HomeWidget.h"

#include "core/Types.h"
#include "models/ContentResultsModel.h"
#include "services/ThemeService.h"

#include <QDate>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLocale>
#include <QMessageBox>
#include <QPixmapCache>
#include <QScrollArea>
#include <QSizePolicy>
#include <QStyle>
#include <QVBoxLayout>
#include <functional>

namespace moodboost {

namespace {

void repolishWidget(QWidget* w)
{
    if (!w) {
        return;
    }
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

QString suggestionBadgeForMediaType(const QString& mediaType)
{
    if (mediaType == QLatin1String("texts")) {
        return QStringLiteral("[Book / Text]");
    }
    if (mediaType == QLatin1String("movies")) {
        return QStringLiteral("[Video]");
    }
    return QStringLiteral("[Audio]");
}

QFrame* createQuickAccessCard(const QString& title,
                              const QString& subtitle,
                              const QString& buttonText,
                              QWidget* parent,
                              std::function<void()> onClick)
{
    auto* card = new QFrame(parent);
    card->setProperty("card", true);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(8);

    auto* tLbl = new QLabel(title, card);
    tLbl->setProperty("role", QStringLiteral("cardTitle"));
    layout->addWidget(tLbl);

    auto* sLbl = new QLabel(subtitle, card);
    sLbl->setProperty("role", QStringLiteral("muted"));
    sLbl->setWordWrap(true);
    layout->addWidget(sLbl, 1);

    layout->addSpacing(4);

    auto* btn = new QPushButton(buttonText, card);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setAccessibleName(title);
    QObject::connect(btn, &QPushButton::clicked, parent, std::move(onClick));
    layout->addWidget(btn, 0, Qt::AlignLeft);

    return card;
}

} // namespace

HomeWidget::HomeWidget(MoodRepository* moodRepo,
                       SettingsRepository* settingsRepo,
                       AchievementRepository* achievementRepo,
                       AffirmationService* affirmationService,
                       StreakService* streakService,
                       ArchiveService* archiveService,
                       AIService* aiService,
                       QWidget* parent)
    : QWidget(parent)
    , m_moodRepo(moodRepo)
    , m_settingsRepo(settingsRepo)
    , m_achievementRepo(achievementRepo)
    , m_affirmationService(affirmationService)
    , m_streakService(streakService)
    , m_archiveService(archiveService)
    , m_aiService(aiService)
{
    setObjectName(QStringLiteral("PageCanvas"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scrollArea);

    auto* content = new QWidget(scrollArea);
    content->setObjectName(QStringLiteral("ScrollCanvas"));
    auto* root = new QVBoxLayout(content);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(18);

    // Header
    auto* headerRow = new QHBoxLayout();
    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(4);
    m_welcomeLabel = new QLabel(tr("Welcome"), content);
    m_welcomeLabel->setProperty("role", QStringLiteral("pageTitle"));
    titleCol->addWidget(m_welcomeLabel);

    m_dateLabel = new QLabel(content);
    m_dateLabel->setProperty("role", QStringLiteral("muted"));
    titleCol->addWidget(m_dateLabel);
    headerRow->addLayout(titleCol, 1);
    root->addLayout(headerRow);

    // Gentle Check-In Support Banner (§4.10)
    m_supportBanner = new QFrame(content);
    m_supportBanner->setObjectName(QStringLiteral("BannerSupport"));
    m_supportBanner->hide();
    auto* sbLayout = new QVBoxLayout(m_supportBanner);
    sbLayout->setContentsMargins(18, 14, 18, 14);
    sbLayout->setSpacing(10);
    auto* sbText = new QLabel(
        tr("We noticed things have felt heavy over the last few days. Gentle support resources and calming exercises are available whenever you need them."),
        m_supportBanner);
    sbText->setWordWrap(true);
    sbLayout->addWidget(sbText);

    auto* sbButtons = new QHBoxLayout();
    sbButtons->setSpacing(10);
    auto* sbSupportBtn = new QPushButton(tr("Support Resources"), m_supportBanner);
    sbSupportBtn->setProperty("primary", true);
    sbSupportBtn->setCursor(Qt::PointingHandCursor);
    sbSupportBtn->setAccessibleName(tr("Open support resources"));
    auto* sbBreathBtn = new QPushButton(tr("Breathing Exercise"), m_supportBanner);
    sbBreathBtn->setCursor(Qt::PointingHandCursor);
    sbBreathBtn->setAccessibleName(tr("Open breathing exercise"));
    auto* sbDismissBtn = new QPushButton(tr("Dismiss"), m_supportBanner);
    sbDismissBtn->setCursor(Qt::PointingHandCursor);
    sbDismissBtn->setAccessibleName(tr("Dismiss support check-in banner"));
    sbButtons->addWidget(sbSupportBtn);
    sbButtons->addWidget(sbBreathBtn);
    sbButtons->addStretch(1);
    sbButtons->addWidget(sbDismissBtn);
    sbLayout->addLayout(sbButtons);
    root->addWidget(m_supportBanner);

    connect(sbSupportBtn, &QPushButton::clicked, this, &HomeWidget::navigateToSupportRequested);
    connect(sbBreathBtn, &QPushButton::clicked, this, &HomeWidget::navigateToBreathingRequested);
    connect(sbDismissBtn, &QPushButton::clicked, this, &HomeWidget::onDismissSupportBanner);

    // Top row: Daily Affirmation + Streak & Achievements
    auto* topCardsRow = new QHBoxLayout();
    topCardsRow->setSpacing(18);

    auto* affCard = new QFrame(content);
    affCard->setProperty("card", true);
    auto* affLayout = new QVBoxLayout(affCard);
    affLayout->setContentsMargins(20, 18, 20, 18);
    affLayout->setSpacing(12);

    auto* affHeader = new QHBoxLayout();
    affHeader->setSpacing(10);
    auto* affTitle = new QLabel(tr("Daily Affirmation"), affCard);
    affTitle->setProperty("role", QStringLiteral("cardTitle"));
    affHeader->addWidget(affTitle, 1);

    m_refreshAffirmationBtn = new QPushButton(tr("Refresh"), affCard);
    m_refreshAffirmationBtn->setCursor(Qt::PointingHandCursor);
    m_refreshAffirmationBtn->setAccessibleName(tr("Refresh daily affirmation"));
    affHeader->addWidget(m_refreshAffirmationBtn);
    affLayout->addLayout(affHeader);

    m_affirmationLabel = new QLabel(affCard);
    m_affirmationLabel->setProperty("role", QStringLiteral("affirmationText"));
    m_affirmationLabel->setWordWrap(true);
    m_affirmationLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    affLayout->addWidget(m_affirmationLabel, 1);

    m_affirmationSourceLabel = new QLabel(affCard);
    m_affirmationSourceLabel->setProperty("role", QStringLiteral("muted"));
    affLayout->addWidget(m_affirmationSourceLabel);
    topCardsRow->addWidget(affCard, 3);

    auto* streakCard = new QFrame(content);
    streakCard->setProperty("card", true);
    auto* streakLayout = new QVBoxLayout(streakCard);
    streakLayout->setContentsMargins(20, 18, 20, 18);
    streakLayout->setSpacing(8);

    auto* streakTitle = new QLabel(tr("Streak & Milestones"), streakCard);
    streakTitle->setProperty("role", QStringLiteral("cardTitle"));
    streakLayout->addWidget(streakTitle);

    m_streakHeadlineLabel = new QLabel(tr("0-day streak"), streakCard);
    m_streakHeadlineLabel->setProperty("role", QStringLiteral("metricValue"));
    streakLayout->addWidget(m_streakHeadlineLabel);

    m_streakDetailLabel = new QLabel(streakCard);
    m_streakDetailLabel->setProperty("role", QStringLiteral("muted"));
    m_streakDetailLabel->setWordWrap(true);
    streakLayout->addWidget(m_streakDetailLabel);

    m_recentMilestonesList = new QListWidget(streakCard);
    m_recentMilestonesList->setProperty("embedded", true);
    m_recentMilestonesList->setIconSize(QSize(18, 18));
    m_recentMilestonesList->setSelectionMode(QAbstractItemView::NoSelection);
    m_recentMilestonesList->setFocusPolicy(Qt::NoFocus);
    m_recentMilestonesList->setFixedHeight(78);
    m_recentMilestonesList->setAccessibleName(tr("Recent unlocked achievements"));
    streakLayout->addWidget(m_recentMilestonesList);
    topCardsRow->addWidget(streakCard, 2);

    root->addLayout(topCardsRow);

    // Quick Mood Logger Card — 5-column aligned grid + live selection badge
    auto* moodCard = new QFrame(content);
    moodCard->setProperty("card", true);
    auto* moodLayout = new QVBoxLayout(moodCard);
    moodLayout->setContentsMargins(20, 18, 20, 18);
    moodLayout->setSpacing(12);

    auto* moodHeaderRow = new QHBoxLayout();
    moodHeaderRow->setSpacing(12);

    auto* moodTitle = new QLabel(tr("Quick Mood Check-In"), moodCard);
    moodTitle->setProperty("role", QStringLiteral("cardTitle"));
    moodHeaderRow->addWidget(moodTitle);

    auto* moodBadge = new QLabel(tr("Select a mood"), moodCard);
    moodBadge->setObjectName(QStringLiteral("homeMoodSelectionBadge"));
    moodBadge->setProperty("role", QStringLiteral("moodBadge"));
    moodBadge->setProperty("active", false);
    moodHeaderRow->addWidget(moodBadge);

    moodHeaderRow->addStretch(1);

    m_toggleMoreBtn = new QPushButton(tr("Show more emotions"), moodCard);
    m_toggleMoreBtn->setCheckable(true);
    m_toggleMoreBtn->setCursor(Qt::PointingHandCursor);
    m_toggleMoreBtn->setAccessibleName(tr("Toggle additional emotions"));
    moodHeaderRow->addWidget(m_toggleMoreBtn);
    moodLayout->addLayout(moodHeaderRow);

    m_moodGroup = new QButtonGroup(this);
    m_moodGroup->setExclusive(true);

    constexpr int kMoodGridColumns = 5;
    auto* primaryGrid = new QGridLayout();
    primaryGrid->setContentsMargins(0, 0, 0, 0);
    primaryGrid->setHorizontalSpacing(10);
    primaryGrid->setVerticalSpacing(10);
    for (int c = 0; c < kMoodGridColumns; ++c) {
        primaryGrid->setColumnStretch(c, 1);
    }

    m_moreMoodsPanel = new QWidget(moodCard);
    m_moreMoodsPanel->setProperty("transparent", true);
    auto* moreGrid = new QGridLayout(m_moreMoodsPanel);
    moreGrid->setContentsMargins(0, 0, 0, 0);
    moreGrid->setHorizontalSpacing(10);
    moreGrid->setVerticalSpacing(10);
    for (int c = 0; c < kMoodGridColumns; ++c) {
        moreGrid->setColumnStretch(c, 1);
    }
    m_moreMoodsPanel->hide();

    const auto& defs = allMoodDefinitions();
    int primaryIdx = 0;
    int secondaryIdx = 0;
    for (int i = 0; i < defs.size(); ++i) {
        const auto& d = defs[i];
        auto* btn = new QPushButton(QStringLiteral("%1  %2").arg(d.emoji, d.label), moodCard);
        btn->setCheckable(true);
        btn->setProperty("mood", true);
        btn->setProperty("moodKey", d.key);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(34);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setAccessibleName(tr("Mood: %1").arg(d.label));
        m_moodGroup->addButton(btn, i);

        if (d.primary) {
            primaryGrid->addWidget(btn, primaryIdx / kMoodGridColumns, primaryIdx % kMoodGridColumns);
            ++primaryIdx;
        } else {
            moreGrid->addWidget(btn, secondaryIdx / kMoodGridColumns, secondaryIdx % kMoodGridColumns);
            ++secondaryIdx;
        }
    }

    moodLayout->addLayout(primaryGrid);
    moodLayout->addWidget(m_moreMoodsPanel);

    connect(m_moodGroup, &QButtonGroup::buttonToggled, this, [moodBadge](QAbstractButton* btn, bool checked) {
        if (checked && btn) {
            moodBadge->setText(QObject::tr("Selected: %1").arg(btn->text().simplified()));
            moodBadge->setProperty("active", true);
            repolishWidget(moodBadge);
        }
        if (btn) {
            repolishWidget(btn);
        }
    });

    connect(m_toggleMoreBtn, &QPushButton::toggled, this, [this](bool checked) {
        m_moreMoodsPanel->setVisible(checked);
        m_toggleMoreBtn->setText(checked ? tr("Show fewer emotions") : tr("Show more emotions"));
    });

    m_quickNoteEdit = new QPlainTextEdit(moodCard);
    m_quickNoteEdit->setPlaceholderText(tr("Add an optional quick note..."));
    m_quickNoteEdit->setFixedHeight(74);
    m_quickNoteEdit->setAccessibleName(tr("Quick mood note"));
    moodLayout->addWidget(m_quickNoteEdit);

    auto* saveRow = new QHBoxLayout();
    saveRow->addStretch(1);
    m_saveQuickMoodBtn = new QPushButton(tr("Save Mood"), moodCard);
    m_saveQuickMoodBtn->setProperty("primary", true);
    m_saveQuickMoodBtn->setCursor(Qt::PointingHandCursor);
    m_saveQuickMoodBtn->setAccessibleName(tr("Save quick mood entry"));
    saveRow->addWidget(m_saveQuickMoodBtn);
    moodLayout->addLayout(saveRow);
    root->addWidget(moodCard);

    // Automatic Mood-Based Internet Archive Suggestions Card
    auto* suggCard = new QFrame(content);
    suggCard->setProperty("card", true);
    auto* suggLayout = new QVBoxLayout(suggCard);
    suggLayout->setContentsMargins(20, 18, 20, 18);
    suggLayout->setSpacing(10);

    auto* suggHeader = new QHBoxLayout();
    suggHeader->setSpacing(10);
    auto* suggTitle = new QLabel(tr("Suggested for Your Mood (Internet Archive)"), suggCard);
    suggTitle->setProperty("role", QStringLiteral("cardTitle"));
    suggHeader->addWidget(suggTitle);

    m_suggestionsMoodBadge = new QLabel(tr("General wellness"), suggCard);
    m_suggestionsMoodBadge->setProperty("role", QStringLiteral("moodBadge"));
    suggHeader->addWidget(m_suggestionsMoodBadge);
    suggHeader->addStretch(1);

    m_refreshSuggestionsBtn = new QPushButton(tr("Refresh"), suggCard);
    m_refreshSuggestionsBtn->setCursor(Qt::PointingHandCursor);
    m_refreshSuggestionsBtn->setAccessibleName(tr("Refresh mood-based suggestions from archive.org"));
    suggHeader->addWidget(m_refreshSuggestionsBtn);

    auto* browseLibBtn = new QPushButton(tr("Browse Library"), suggCard);
    browseLibBtn->setCursor(Qt::PointingHandCursor);
    browseLibBtn->setAccessibleName(tr("Open Internet Archive Wellness Library"));
    suggHeader->addWidget(browseLibBtn);
    suggLayout->addLayout(suggHeader);

    m_suggestionsStatusLabel = new QLabel(
        tr("Books, quotes, songs, motivational speeches, and calming videos tailored to your latest mood from archive.org."),
        suggCard);
    m_suggestionsStatusLabel->setProperty("role", QStringLiteral("muted"));
    m_suggestionsStatusLabel->setWordWrap(true);
    suggLayout->addWidget(m_suggestionsStatusLabel);

    m_moodSuggestionsList = new QListWidget(suggCard);
    m_moodSuggestionsList->setProperty("embedded", true);
    m_moodSuggestionsList->setIconSize(QSize(56, 56));
    m_moodSuggestionsList->setSpacing(4);
    m_moodSuggestionsList->setUniformItemSizes(true);
    m_moodSuggestionsList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_moodSuggestionsList->setMinimumHeight(210);
    m_moodSuggestionsList->setMaximumHeight(290);
    m_moodSuggestionsList->setAccessibleName(tr("Automatic mood-based Internet Archive suggestions"));
    suggLayout->addWidget(m_moodSuggestionsList);
    root->addWidget(suggCard);

    connect(m_refreshSuggestionsBtn, &QPushButton::clicked, this, &HomeWidget::onRefreshMoodSuggestions);
    connect(browseLibBtn, &QPushButton::clicked, this, &HomeWidget::navigateToLibraryRequested);
    connect(m_moodSuggestionsList, &QListWidget::itemClicked, this, &HomeWidget::onSuggestionItemActivated);
    connect(m_moodSuggestionsList, &QListWidget::itemActivated, this, &HomeWidget::onSuggestionItemActivated);

    // 4 Quick Access Cards — equal 2x2 column stretches
    auto* quickGrid = new QGridLayout();
    quickGrid->setContentsMargins(0, 0, 0, 0);
    quickGrid->setHorizontalSpacing(18);
    quickGrid->setVerticalSpacing(18);
    quickGrid->setColumnStretch(0, 1);
    quickGrid->setColumnStretch(1, 1);

    quickGrid->addWidget(
        createQuickAccessCard(tr("To-Do List"),
                              tr("Organize daily tasks and start a calm Pomodoro focus timer."),
                              tr("Open Tasks"),
                              content,
                              [this]() { emit navigateToTasksRequested(); }),
        0, 0);
    quickGrid->addWidget(
        createQuickAccessCard(tr("Calming Audio & Songs"),
                              tr("Stream relaxing music, songs, and motivational talks from archive.org."),
                              tr("Listen Now"),
                              content,
                              [this]() { emit navigateToCalmingAudioRequested(); }),
        0, 1);
    quickGrid->addWidget(
        createQuickAccessCard(tr("Mood-Boosting Games"),
                              tr("Play relaxing, offline mini-games gently tuned to your mood."),
                              tr("Play Games"),
                              content,
                              [this]() { emit navigateToGamesRequested(); }),
        1, 0);
    quickGrid->addWidget(
        createQuickAccessCard(tr("Breathing Exercise"),
                              tr("Follow guided 4-7-8 or box breathing for instant grounding."),
                              tr("Start Breathing"),
                              content,
                              [this]() { emit navigateToBreathingRequested(); }),
        1, 1);
    root->addLayout(quickGrid);
    root->addStretch(1);

    scrollArea->setWidget(content);

    connect(m_saveQuickMoodBtn, &QPushButton::clicked, this, &HomeWidget::onQuickLogSubmitted);
    connect(m_refreshAffirmationBtn, &QPushButton::clicked, this, &HomeWidget::onRefreshAffirmation);

    if (m_affirmationService) {
        connect(m_affirmationService, &AffirmationService::affirmationReady, this,
                [this](const QString& text, bool fromAi) {
                    m_affirmationLabel->setText(text);
                    m_affirmationSourceLabel->setText(
                        fromAi ? tr("Generated locally on your device") : tr("Curated daily affirmation"));
                    m_refreshAffirmationBtn->setEnabled(true);
                });
    }
    if (m_archiveService) {
        connect(m_archiveService, &ArchiveService::moodSuggestionsReady, this,
                [this](const ArchiveSearchPage& page, const QString& moodKey) {
                    m_suggestionsInFlight = false;
                    m_hasLoadedSuggestions = true;
                    m_lastSuggestedMood = moodKey;
                    m_refreshSuggestionsBtn->setEnabled(true);
                    m_suggestedItems = page.items;
                    m_moodSuggestionsList->clear();

                    for (int i = 0; i < m_suggestedItems.size(); ++i) {
                        const auto& item = m_suggestedItems[i];
                        const QString badge = suggestionBadgeForMediaType(item.mediaType);
                        auto* li = new QListWidgetItem(QStringLiteral("%1  %2").arg(badge, item.title));
                        li->setData(Qt::UserRole, i);
                        li->setData(Qt::UserRole + 1, item.identifier);
                        QPixmap thumb;
                        if (QPixmapCache::find(ContentResultsModel::pixmapCacheKey(item.identifier), &thumb)) {
                            li->setIcon(QIcon(thumb));
                        } else {
                            li->setIcon(QIcon(ArchiveService::placeholderThumbnail(item.mediaType, 56)));
                            m_archiveService->requestThumbnail(item.identifier);
                        }
                        if (!item.description.isEmpty()) {
                            li->setToolTip(item.description);
                        }
                        m_moodSuggestionsList->addItem(li);
                    }

                    if (m_suggestedItems.isEmpty()) {
                        m_suggestionsStatusLabel->setText(
                            tr("No suggestions returned right now. Click Refresh or open the Wellness Library to search archive.org."));
                    } else {
                        m_suggestionsStatusLabel->setText(
                            tr("Click any book, song, speech, or video below to read or play it directly in the Wellness Library."));
                    }
                });

        connect(m_archiveService, &ArchiveService::moodSuggestionsFailed, this,
                [this](const QString& errorMessage) {
                    m_suggestionsInFlight = false;
                    m_refreshSuggestionsBtn->setEnabled(true);
                    m_moodSuggestionsList->clear();
                    m_suggestedItems.clear();
                    m_suggestionsStatusLabel->setText(
                        tr("You appear to be offline. Connect to the internet for live mood-based books, songs, and videos (%1).")
                            .arg(errorMessage));
                });

        connect(m_archiveService, &ArchiveService::thumbnailReady, this,
                [this](const QString& identifier) {
                    QPixmap thumb;
                    if (!QPixmapCache::find(ContentResultsModel::pixmapCacheKey(identifier), &thumb)) {
                        return;
                    }
                    const QIcon icon(thumb);
                    for (int row = 0; row < m_moodSuggestionsList->count(); ++row) {
                        if (auto* li = m_moodSuggestionsList->item(row)) {
                            if (li->data(Qt::UserRole + 1).toString() == identifier) {
                                li->setIcon(icon);
                            }
                        }
                    }
                });
    }
    if (m_moodRepo) {
        connect(m_moodRepo, &MoodRepository::moodsChanged, this, &HomeWidget::refreshDashboard);
    }
    if (m_achievementRepo) {
        connect(m_achievementRepo, &AchievementRepository::achievementUnlocked, this,
                [this](const QString&) { refreshDashboard(); });
    }
    if (m_settingsRepo) {
        connect(m_settingsRepo, &SettingsRepository::settingChanged, this, [this](const QString& key) {
            if (key == QStringLiteral("display_name")
                || key == QStringLiteral("support_banner_dismissed_at")
                || key == QStringLiteral("online_content_enabled")) {
                refreshDashboard();
            }
        });
    }
}

void HomeWidget::refreshDashboard()
{
    const QString name = m_settingsRepo ? m_settingsRepo->displayName().trimmed() : QString();
    m_welcomeLabel->setText(name.isEmpty() ? tr("Welcome") : tr("Welcome, %1").arg(name));
    m_dateLabel->setText(QLocale().toString(QDate::currentDate(), QLocale::LongFormat));

    QString latestKey;
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            latestKey = latest->moodKey;
        }
    }

    if (m_affirmationService && m_affirmationLabel->text().isEmpty()) {
        m_affirmationLabel->setText(m_affirmationService->dailyCuratedAffirmation(latestKey, QDate::currentDate()));
        m_affirmationSourceLabel->setText(tr("Curated daily affirmation"));
    }

    if (m_moodRepo && m_streakService) {
        const auto entries = m_moodRepo->fetchAll();
        const StreakMetrics metrics = StreakService::calculateMetrics(entries, QDate::currentDate());
        m_streakHeadlineLabel->setText(tr("%1-day streak").arg(metrics.currentStreak));
        m_streakDetailLabel->setText(
            tr("Longest: %1 days  •  Total entries: %2").arg(metrics.longestStreak).arg(metrics.totalEntries));
    }

    if (m_achievementRepo) {
        m_recentMilestonesList->clear();
        const auto unlocked = m_achievementRepo->fetchUnlockedDesc();
        const int count = qMin(5, unlocked.size());
        for (int i = 0; i < count; ++i) {
            const auto def = AchievementRepository::definitionFor(unlocked[i].achievementId);
            auto* item = new QListWidgetItem(def.title, m_recentMilestonesList);
            ThemeService::setThemedIcon(item, QStringLiteral(":/icons/ui/trophy.svg"));
        }
        if (count == 0) {
            m_recentMilestonesList->addItem(tr("Log moods and play activities to unlock milestones."));
        }
    }

    if (const auto def = findMoodDefinition(latestKey)) {
        m_suggestionsMoodBadge->setText(tr("Based on: %1 %2").arg(def->emoji, def->label));
    } else {
        m_suggestionsMoodBadge->setText(tr("General wellness"));
    }

    updateSupportBannerVisibility();
    fetchMoodSuggestionsIfNeeded(latestKey, false);
}

void HomeWidget::fetchMoodSuggestionsIfNeeded(const QString& latestMoodKey, bool force)
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (!online) {
        m_suggestedItems.clear();
        m_moodSuggestionsList->clear();
        m_suggestionsStatusLabel->setText(
            tr("Internet Archive suggestions are turned off in Settings. Enable Internet Archive in Profile & Settings for automatic mood-based picks."));
        return;
    }
    if (!m_archiveService) {
        return;
    }
    if (!force && (m_suggestionsInFlight || (m_hasLoadedSuggestions && m_lastSuggestedMood == latestMoodKey))) {
        return;
    }

    m_suggestionsInFlight = true;
    m_refreshSuggestionsBtn->setEnabled(false);
    m_suggestionsStatusLabel->setText(tr("Loading books, songs, speeches & videos for your mood from archive.org…"));
    m_archiveService->fetchMoodSuggestions(latestMoodKey, 8);
}

void HomeWidget::onRefreshMoodSuggestions()
{
    QString latestKey;
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            latestKey = latest->moodKey;
        }
    }
    fetchMoodSuggestionsIfNeeded(latestKey, true);
}

void HomeWidget::onSuggestionItemActivated(QListWidgetItem* listItem)
{
    if (!listItem) {
        return;
    }
    const int idx = listItem->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_suggestedItems.size()) {
        return;
    }
    emit openArchiveItemRequested(m_suggestedItems.at(idx));
}

void HomeWidget::updateSupportBannerVisibility()
{
    if (!m_moodRepo || !m_settingsRepo) {
        m_supportBanner->hide();
        return;
    }

    constexpr qint64 kSevenDaysMs = 7LL * 24LL * 3600LL * 1000LL;
    const bool threeLowDays = m_moodRepo->hasThreeConsecutiveLowValenceLoggedDays(-1.5);
    const qint64 dismissedAt = m_settingsRepo->supportBannerDismissedAtMs();
    const bool cooldownElapsed = (dismissedAt <= 0) || ((currentUtcMs() - dismissedAt) >= kSevenDaysMs);
    m_supportBanner->setVisible(threeLowDays && cooldownElapsed);
}

void HomeWidget::onQuickLogSubmitted()
{
    if (!m_moodRepo) {
        return;
    }

    auto* checked = m_moodGroup->checkedButton();
    if (!checked) {
        QMessageBox::information(this, tr("Select a Mood"), tr("Please click one of the mood buttons above before saving."));
        return;
    }

    const QString key = checked->property("moodKey").toString();
    const auto def = findMoodDefinition(key);

    MoodEntry entry;
    entry.moodKey = key;
    entry.valence = def ? def->valence : 0;
    entry.note = m_quickNoteEdit->toPlainText().trimmed();
    entry.createdAt = currentUtcMs();
    entry.tzOffsetMin = currentTzOffsetMinutes();

    m_moodRepo->insert(entry);
    if (m_streakService && m_achievementRepo) {
        m_streakService->evaluateAndAwardMilestones(*m_moodRepo, *m_achievementRepo);
    }

    m_quickNoteEdit->clear();
    m_moodGroup->setExclusive(false);
    checked->setChecked(false);
    m_moodGroup->setExclusive(true);
    repolishWidget(checked);

    if (auto* badge = findChild<QLabel*>(QStringLiteral("homeMoodSelectionBadge"))) {
        badge->setText(tr("Mood saved!"));
        badge->setProperty("active", true);
        repolishWidget(badge);
    }

    // Force-refresh suggestions immediately for the newly logged mood
    m_hasLoadedSuggestions = false;
    refreshDashboard();
}

void HomeWidget::onRefreshAffirmation()
{
    if (!m_affirmationService) {
        return;
    }

    QString latestKey;
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            latestKey = latest->moodKey;
        }
    }

    const bool preferAi = m_settingsRepo && m_settingsRepo->aiEnabled() && m_aiService && m_aiService->isModelReadyOnDisk();
    if (preferAi) {
        m_refreshAffirmationBtn->setEnabled(false);
        m_affirmationService->requestAffirmation(latestKey, true, m_aiService);
    } else {
        m_affirmationLabel->setText(m_affirmationService->refreshCuratedAffirmation(latestKey));
        m_affirmationSourceLabel->setText(tr("Curated daily affirmation"));
    }
}

void HomeWidget::onDismissSupportBanner()
{
    if (m_settingsRepo) {
        m_settingsRepo->setSupportBannerDismissedAtMs(currentUtcMs());
    }
    m_supportBanner->hide();
}

void HomeWidget::clearForLock()
{
    m_welcomeLabel->clear();
    m_dateLabel->clear();
    m_affirmationLabel->clear();
    m_affirmationSourceLabel->clear();
    m_streakHeadlineLabel->clear();
    m_streakDetailLabel->clear();
    m_recentMilestonesList->clear();
    m_quickNoteEdit->clear();
    m_supportBanner->hide();
    m_moodSuggestionsList->clear();
    m_suggestedItems.clear();
    m_lastSuggestedMood.clear();
    m_hasLoadedSuggestions = false;
    m_suggestionsInFlight = false;
    m_refreshSuggestionsBtn->setEnabled(true);

    if (auto* checked = m_moodGroup->checkedButton()) {
        m_moodGroup->setExclusive(false);
        checked->setChecked(false);
        m_moodGroup->setExclusive(true);
        repolishWidget(checked);
    }
    if (auto* badge = findChild<QLabel*>(QStringLiteral("homeMoodSelectionBadge"))) {
        badge->setText(tr("Select a mood"));
        badge->setProperty("active", false);
        repolishWidget(badge);
    }
}

} // namespace moodboost
