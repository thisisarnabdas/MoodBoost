// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/GamesWidget.h"

#include "games/BreathingExerciseWidget.h"
#include "games/Game2048Widget.h"
#include "games/GratitudeJournalWidget.h"
#include "games/MemoryMatchWidget.h"
#include "games/MinesweeperWidget.h"
#include "games/SnakeGameWidget.h"
#include "games/TetrisWidget.h"
#include "games/TicTacToeWidget.h"
#include "services/ThemeService.h"

#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidgetItem>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QVector>

namespace moodboost {

namespace {

struct ToolMeta {
    int stackIndex;
    QString iconPath;
    QString title;
    QString subtitle;
};

QVector<ToolMeta> allToolsMeta() {
    return {
        {1, QStringLiteral(":/icons/ui/breathing.svg"),   QObject::tr("Breathing Exercise"), QObject::tr("Guided Box (4-4-4-4) and 4-7-8 calm breathing")},
        {2, QStringLiteral(":/icons/ui/gratitude.svg"),   QObject::tr("Gratitude Journal"),  QObject::tr("Daily prompts, gentle reflection, and history")},
        {3, QStringLiteral(":/icons/ui/memory.svg"),      QObject::tr("Memory Match"),       QObject::tr("Relaxing 4x4 card matching puzzle")},
        {4, QStringLiteral(":/icons/ui/game2048.svg"),    QObject::tr("2048"),               QObject::tr("Calm sliding tile puzzle with undo")},
        {5, QStringLiteral(":/icons/ui/snake.svg"),       QObject::tr("Snake"),              QObject::tr("Classic focus game paced to your mood")},
        {6, QStringLiteral(":/icons/ui/tictactoe.svg"),   QObject::tr("Tic-Tac-Toe"),        QObject::tr("Easy, Medium, or Hard computer opponent")},
        {7, QStringLiteral(":/icons/ui/minesweeper.svg"), QObject::tr("Minesweeper"),        QObject::tr("Logic grid with a guaranteed safe first click")},
        {8, QStringLiteral(":/icons/ui/tetris.svg"),      QObject::tr("Tetris"),             QObject::tr("Mindful block stacking puzzle")}
    };
}

QHBoxLayout* buildToolCardHeader(const QString& iconPath, const QString& title, QWidget* parent) {
    auto* row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    auto* iconLbl = new QLabel(parent);
    ThemeService::setThemedIconPixmap(iconLbl, iconPath, 22);
    iconLbl->setFixedSize(22, 22);
    row->addWidget(iconLbl);
    auto* head = new QLabel(title, parent);
    head->setProperty("role", QStringLiteral("cardTitle"));
    row->addWidget(head, 1);
    return row;
}

} // namespace

GamesWidget::GamesWidget(MoodRepository* moodRepo,
                         GratitudeRepository* gratitudeRepo,
                         GameStatsRepository* statsRepo,
                         AchievementRepository* achievementRepo,
                         SettingsRepository* settingsRepo,
                         AIService* aiService,
                         QWidget* parent)
    : QWidget(parent)
    , m_moodRepo(moodRepo)
    , m_gratitudeRepo(gratitudeRepo)
    , m_statsRepo(statsRepo)
    , m_achievementRepo(achievementRepo)
    , m_settingsRepo(settingsRepo) {
    setObjectName(QStringLiteral("PageCanvas"));
    m_audio = new GameAudio(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    auto* headerRow = new QHBoxLayout();
    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLabel = new QLabel(tr("Mindfulness & Games"), this);
    titleLabel->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(titleLabel);

    auto* subLabel = new QLabel(tr("Guided grounding tools and offline mini-games gently tuned to your current mood."), this);
    subLabel->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(subLabel);

    auto* muteBtn = new QPushButton(tr("Sound On"), this);
    ThemeService::setThemedIcon(muteBtn, QStringLiteral(":/icons/ui/sound_on.svg"));
    muteBtn->setIconSize(QSize(18, 18));
    muteBtn->setCheckable(true);
    muteBtn->setCursor(Qt::PointingHandCursor);
    connect(muteBtn, &QPushButton::toggled, this, [this, muteBtn](bool muted) {
        m_audio->setMuted(muted);
        ThemeService::setThemedIcon(muteBtn, muted ? QStringLiteral(":/icons/ui/sound_off.svg")
                                                   : QStringLiteral(":/icons/ui/sound_on.svg"));
        muteBtn->setText(muted ? tr("Muted") : tr("Sound On"));
    });

    headerRow->addLayout(headerCol, 1);
    headerRow->addWidget(muteBtn, 0, Qt::AlignTop);
    root->addLayout(headerRow);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    // Tab 1: Recommended
    auto* recScroll = new QScrollArea(this);
    recScroll->setWidgetResizable(true);
    recScroll->setFrameShape(QFrame::NoFrame);
    m_recommendedContainer = new QWidget(recScroll);
    m_recommendedContainer->setObjectName(QStringLiteral("ScrollCanvas"));
    recScroll->setWidget(m_recommendedContainer);
    m_tabs->addTab(recScroll, tr("Recommended"));

    // Tab 2: All Games (launcher + active game stack)
    m_toolStack = new QStackedWidget(this);

    auto* launcherScroll = new QScrollArea(m_toolStack);
    launcherScroll->setWidgetResizable(true);
    launcherScroll->setFrameShape(QFrame::NoFrame);
    auto* launcherPage = new QWidget(launcherScroll);
    launcherPage->setObjectName(QStringLiteral("ScrollCanvas"));
    auto* launcherOuter = new QVBoxLayout(launcherPage);
    launcherOuter->setContentsMargins(18, 18, 18, 18);
    launcherOuter->setSpacing(16);

    auto* launcherGrid = new QGridLayout();
    launcherGrid->setHorizontalSpacing(16);
    launcherGrid->setVerticalSpacing(16);
    launcherGrid->setColumnStretch(0, 1);
    launcherGrid->setColumnStretch(1, 1);

    const auto tools = allToolsMeta();
    for (int i = 0; i < tools.size(); ++i) {
        const ToolMeta& meta = tools.at(i);
        auto* card = new QFrame(launcherPage);
        card->setProperty("card", true);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(20, 18, 20, 18);
        cl->setSpacing(8);

        cl->addLayout(buildToolCardHeader(meta.iconPath, meta.title, card));

        auto* sub = new QLabel(meta.subtitle, card);
        sub->setProperty("role", QStringLiteral("muted"));
        sub->setWordWrap(true);

        auto* openBtn = new QPushButton(tr("Open"), card);
        openBtn->setProperty("primary", true);
        openBtn->setCursor(Qt::PointingHandCursor);
        connect(openBtn, &QPushButton::clicked, this, [this, idx = meta.stackIndex]() {
            openToolByIndex(idx);
        });

        cl->addWidget(sub, 1);
        cl->addSpacing(4);
        cl->addWidget(openBtn, 0, Qt::AlignLeft);
        launcherGrid->addWidget(card, i / 2, i % 2);
    }
    launcherOuter->addLayout(launcherGrid);
    launcherOuter->addStretch(1);
    launcherScroll->setWidget(launcherPage);
    m_toolStack->addWidget(launcherScroll); // index 0

    // Instantiate the 8 tool widgets
    m_breathing = new BreathingExerciseWidget(m_audio, m_toolStack);
    m_gratitude = new GratitudeJournalWidget(m_gratitudeRepo, m_settingsRepo, aiService, m_toolStack);
    m_memory = new MemoryMatchWidget(m_statsRepo, m_achievementRepo, m_audio, m_toolStack);
    m_game2048 = new Game2048Widget(m_statsRepo, m_achievementRepo, m_audio, m_toolStack);
    m_snake = new SnakeGameWidget(m_statsRepo, m_achievementRepo, m_audio, m_toolStack);
    m_ticTacToe = new TicTacToeWidget(m_statsRepo, m_achievementRepo, m_audio, m_toolStack);
    m_minesweeper = new MinesweeperWidget(m_statsRepo, m_achievementRepo, m_audio, m_toolStack);
    m_tetris = new TetrisWidget(m_statsRepo, m_achievementRepo, m_audio, m_toolStack);

    auto wrapTool = [this](const QString& title, QWidget* toolWidget) {
        auto* page = new QWidget(m_toolStack);
        page->setProperty("transparent", true);
        auto* pl = new QVBoxLayout(page);
        pl->setContentsMargins(18, 16, 18, 16);
        pl->setSpacing(12);

        auto* bar = new QHBoxLayout();
        bar->setSpacing(12);
        auto* backBtn = new QPushButton(tr("← Back to All Activities"), page);
        backBtn->setCursor(Qt::PointingHandCursor);
        auto* nameLbl = new QLabel(title, page);
        nameLbl->setProperty("role", QStringLiteral("cardTitle"));

        connect(backBtn, &QPushButton::clicked, this, [this]() {
            m_snake->pauseGame();
            m_tetris->pauseGame();
            m_breathing->endSession();
            m_toolStack->setCurrentIndex(0);
        });

        bar->addWidget(backBtn);
        bar->addWidget(nameLbl);
        bar->addStretch(1);
        pl->addLayout(bar);
        pl->addWidget(toolWidget, 1);
        m_toolStack->addWidget(page);
    };

    wrapTool(tr("Breathing Exercise"), m_breathing);    // 1
    wrapTool(tr("Gratitude Journal"), m_gratitude);     // 2
    wrapTool(tr("Memory Match"), m_memory);             // 3
    wrapTool(tr("2048"), m_game2048);                   // 4
    wrapTool(tr("Snake"), m_snake);                     // 5
    wrapTool(tr("Tic-Tac-Toe"), m_ticTacToe);           // 6
    wrapTool(tr("Minesweeper"), m_minesweeper);         // 7
    wrapTool(tr("Tetris"), m_tetris);                   // 8

    m_tabs->addTab(m_toolStack, tr("All Activities"));

    // Tab 3: Achievements
    auto* achPage = new QWidget(this);
    achPage->setObjectName(QStringLiteral("ScrollCanvas"));
    auto* achLayout = new QVBoxLayout(achPage);
    achLayout->setContentsMargins(18, 18, 18, 18);
    m_achievementsList = new QListWidget(achPage);
    m_achievementsList->setSpacing(4);
    achLayout->addWidget(m_achievementsList);
    m_tabs->addTab(achPage, tr("Achievements"));

    connect(m_gratitude, &GratitudeJournalWidget::supportResourcesRequested,
            this, &GamesWidget::supportResourcesRequested);

    if (m_achievementRepo) {
        connect(m_achievementRepo, &AchievementRepository::achievementUnlocked,
                this, [this](const QString&) { rebuildAchievementsTab(); });
    }
    if (m_moodRepo) {
        connect(m_moodRepo, &MoodRepository::moodsChanged, this, &GamesWidget::refreshState);
    }
    if (m_settingsRepo) {
        connect(m_settingsRepo, &SettingsRepository::settingChanged, this, [this](const QString& key) {
            if (key == QStringLiteral("game_mood_tuning")) {
                refreshState();
            }
        });
    }

    refreshState();
}

void GamesWidget::refreshState() {
    QString latestMoodKey;
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            latestMoodKey = latest->moodKey;
        }
    }
    const bool tuningEnabled = !m_settingsRepo || m_settingsRepo->gameMoodTuningEnabled();
    const GameMoodTuning tuning = computeGameMoodTuning(latestMoodKey, tuningEnabled);

    if (m_snake) {
        m_snake->applyMoodTuning(tuning);
    }
    if (m_game2048) {
        m_game2048->applyMoodTuning(tuning);
    }
    if (m_minesweeper) {
        m_minesweeper->applyMoodTuning(tuning);
    }
    if (m_tetris) {
        m_tetris->applyMoodTuning(tuning);
    }

    rebuildRecommendedTab();
    rebuildAchievementsTab();
    if (m_gratitude) {
        m_gratitude->reloadHistory();
    }
}

void GamesWidget::openBreathingTool() {
    openToolByIndex(1);
}

void GamesWidget::openGratitudeTool() {
    openToolByIndex(2);
}

void GamesWidget::clearForLock() {
    if (m_snake) {
        m_snake->pauseGame();
    }
    if (m_tetris) {
        m_tetris->pauseGame();
    }
    if (m_breathing) {
        m_breathing->endSession();
    }
    if (m_gratitude) {
        m_gratitude->clearForLock();
    }
    if (m_toolStack) {
        m_toolStack->setCurrentIndex(0);
    }
    if (m_achievementsList) {
        m_achievementsList->clear();
    }
    if (m_recommendedContainer) {
        const auto children = m_recommendedContainer->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
        for (QWidget* w : children) {
            delete w;
        }
        delete m_recommendedContainer->layout();
    }
}

void GamesWidget::openToolByIndex(int stackIndex) {
    if (!m_tabs || !m_toolStack) {
        return;
    }
    m_tabs->setCurrentWidget(m_toolStack);
    m_toolStack->setCurrentIndex(stackIndex);

    switch (stackIndex) {
    case 4:
        if (m_game2048) {
            m_game2048->setFocus();
        }
        break;
    case 5:
        if (m_snake) {
            m_snake->setFocus();
        }
        break;
    case 8:
        if (m_tetris) {
            m_tetris->setFocus();
        }
        break;
    default:
        break;
    }
}

void GamesWidget::rebuildRecommendedTab() {
    if (!m_recommendedContainer) {
        return;
    }

    const auto oldChildren = m_recommendedContainer->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget* w : oldChildren) {
        delete w;
    }
    delete m_recommendedContainer->layout();

    auto* layout = new QVBoxLayout(m_recommendedContainer);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(16);

    QString moodKey;
    QString moodLabel = tr("your current state");
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            moodKey = latest->moodKey;
            if (auto def = findMoodDefinition(moodKey)) {
                moodLabel = def->label;
            }
        }
    }

    const bool tuningEnabled = !m_settingsRepo || m_settingsRepo->gameMoodTuningEnabled();
    const GameMoodTuning tuning = computeGameMoodTuning(moodKey, tuningEnabled);

    auto* banner = new QFrame(m_recommendedContainer);
    banner->setObjectName(QStringLiteral("BannerInfo"));
    auto* bl = new QVBoxLayout(banner);
    bl->setContentsMargins(16, 12, 16, 12);

    QString bannerMsg = tr("Tailored suggestions for %1").arg(moodLabel);
    if (tuning.calmPalette) {
        bannerMsg += tr(" (Calm colors and gentler game pace active.)");
    } else if (tuning.speedMultiplier > 1.05) {
        bannerMsg += tr(" (Upbeat game pace active.)");
    }
    auto* bannerLbl = new QLabel(bannerMsg, banner);
    bannerLbl->setWordWrap(true);
    bl->addWidget(bannerLbl);
    layout->addWidget(banner);

    QVector<int> recommendedIndices;
    if (moodKey == QStringLiteral("anxious") || moodKey == QStringLiteral("stressed")) {
        recommendedIndices = {1, 2, 3, 4};
    } else if (moodKey == QStringLiteral("sad") || moodKey == QStringLiteral("lonely")) {
        recommendedIndices = {2, 1, 3, 6};
    } else if (moodKey == QStringLiteral("angry")) {
        recommendedIndices = {1, 8, 4, 2};
    } else if (moodKey == QStringLiteral("bored") || moodKey == QStringLiteral("tired")) {
        recommendedIndices = {5, 8, 7, 4};
    } else {
        recommendedIndices = {2, 1, 4, 3};
    }

    const auto allTools = allToolsMeta();
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(16);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);

    for (int i = 0; i < recommendedIndices.size(); ++i) {
        const int targetIdx = recommendedIndices.at(i);
        const ToolMeta* found = nullptr;
        for (const ToolMeta& m : allTools) {
            if (m.stackIndex == targetIdx) {
                found = &m;
                break;
            }
        }
        if (!found) {
            continue;
        }

        auto* card = new QFrame(m_recommendedContainer);
        card->setProperty("card", true);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(20, 18, 20, 18);
        cl->setSpacing(8);

        cl->addLayout(buildToolCardHeader(found->iconPath, found->title, card));

        auto* sub = new QLabel(found->subtitle, card);
        sub->setProperty("role", QStringLiteral("muted"));
        sub->setWordWrap(true);

        auto* launchBtn = new QPushButton(tr("Start Activity"), card);
        launchBtn->setProperty("primary", true);
        launchBtn->setCursor(Qt::PointingHandCursor);
        connect(launchBtn, &QPushButton::clicked, this, [this, targetIdx]() {
            openToolByIndex(targetIdx);
        });

        cl->addWidget(sub, 1);
        cl->addSpacing(4);
        cl->addWidget(launchBtn, 0, Qt::AlignLeft);
        grid->addWidget(card, i / 2, i % 2);
    }

    layout->addLayout(grid);
    layout->addStretch(1);
}

void GamesWidget::rebuildAchievementsTab() {
    if (!m_achievementsList) {
        return;
    }
    m_achievementsList->clear();
    m_achievementsList->setIconSize(QSize(24, 24));

    QMap<QString, qint64> unlockedMap;
    if (m_achievementRepo) {
        const auto unlocked = m_achievementRepo->fetchUnlockedDesc();
        for (const AchievementRecord& rec : unlocked) {
            unlockedMap.insert(rec.achievementId, rec.unlockedAt);
        }
    }

    const auto& defs = AchievementRepository::allDefinitions();
    for (const AchievementDefinition& def : defs) {
        const bool isUnlocked = unlockedMap.contains(def.id);
        QString text;
        if (isUnlocked) {
            const QDateTime dt = QDateTime::fromMSecsSinceEpoch(unlockedMap.value(def.id));
            text = QStringLiteral("%1: %2\nUnlocked %3")
                       .arg(def.title, def.description, dt.toString(QStringLiteral("yyyy-MM-dd")));
        } else {
            text = QStringLiteral("%1: %2\nLocked")
                       .arg(def.title, def.description);
        }
        auto* item = new QListWidgetItem(text, m_achievementsList);
        ThemeService::setThemedIcon(item, isUnlocked ? QStringLiteral(":/icons/ui/trophy.svg")
                                                     : QStringLiteral(":/icons/lock.svg"));
        if (!isUnlocked) {
            item->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
        }
    }
}

} // namespace moodboost
