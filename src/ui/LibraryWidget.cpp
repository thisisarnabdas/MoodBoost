// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryWidget.h"

#include "services/RecommendationService.h"

#include <QDesktopServices>
#include <QFile>
#include <QMessageBox>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>

namespace moodboost {

namespace {

UnifiedContentItem cachedToUnified(const CachedContentItem& c)
{
    UnifiedContentItem u;
    u.isOnline = true;
    u.isSavedOfflineStub = true;
    u.idOrIdentifier = c.identifier;
    u.title = c.title;
    u.summaryOrDescription = c.description;
    u.category = c.category.isEmpty() ? QStringLiteral("Mindfulness") : c.category;
    u.type = (c.mediaType == QStringLiteral("movies")) ? QStringLiteral("Video") : QStringLiteral("Audio");
    u.mediaType = c.mediaType;
    u.resourceOrMediaUrl = c.mediaUrl;
    u.licenseUrl = c.licenseUrl;
    u.durationOrReadingSec = c.runtimeSec.value_or(0);
    u.isFavorite = c.isFavorite;
    return u;
}

} // namespace

LibraryWidget::LibraryWidget(ContentRepository* contentRepo,
                             MoodRepository* moodRepo,
                             SettingsRepository* settingsRepo,
                             ArchiveService* archiveService,
                             AIService* aiService,
                             QWidget* parent)
    : QWidget(parent)
    , m_contentRepo(contentRepo)
    , m_moodRepo(moodRepo)
    , m_settingsRepo(settingsRepo)
    , m_archiveService(archiveService)
    , m_aiService(aiService)
{
    setObjectName(QStringLiteral("PageCanvas"));
    m_localItems = ContentRepository::loadLocalCuratedLibrary();
    m_resultsModel = new ContentResultsModel(this);
    m_recommendedModel = new ContentResultsModel(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLbl = new QLabel(tr("Wellness Library"), this);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(titleLbl);

    auto* subLbl = new QLabel(tr("Curated offline guides, exercises, meditations, and optional open-license streaming media."), this);
    subLbl->setProperty("role", QStringLiteral("muted"));
    headerCol->addWidget(subLbl);
    root->addLayout(headerCol);

    // Online IP disclosure banner (§4.6)
    m_disclosureBanner = new QFrame(this);
    m_disclosureBanner->setObjectName(QStringLiteral("BannerInfo"));
    m_disclosureBanner->hide();
    auto* dlLayout = new QHBoxLayout(m_disclosureBanner);
    dlLayout->setContentsMargins(16, 10, 16, 10);
    auto* discText = new QLabel(
        tr("Online mode enabled: searches and playback connect directly to archive.org, which will see your IP address and search terms."),
        m_disclosureBanner);
    discText->setWordWrap(true);
    dlLayout->addWidget(discText);
    root->addWidget(m_disclosureBanner);

    // Inline 1-click opt-in banner when online archive.org search is currently disabled
    m_enableOnlineBanner = new QFrame(this);
    m_enableOnlineBanner->setObjectName(QStringLiteral("BannerInfo"));
    m_enableOnlineBanner->hide();
    auto* eoLayout = new QHBoxLayout(m_enableOnlineBanner);
    eoLayout->setContentsMargins(16, 10, 16, 10);
    eoLayout->setSpacing(12);
    auto* eoLbl = new QLabel(
        tr("Offline library active. Want to search & stream free audio/video from Internet Archive (archive.org)? (Enabling connects directly to archive.org.)"),
        m_enableOnlineBanner);
    eoLbl->setWordWrap(true);
    eoLayout->addWidget(eoLbl, 1);
    auto* enableOnlineBtn = new QPushButton(tr("Enable Internet Archive Search"), m_enableOnlineBanner);
    enableOnlineBtn->setProperty("primary", true);
    enableOnlineBtn->setCursor(Qt::PointingHandCursor);
    connect(enableOnlineBtn, &QPushButton::clicked, this, &LibraryWidget::onEnableOnlineContentClicked);
    eoLayout->addWidget(enableOnlineBtn);
    root->addWidget(m_enableOnlineBanner);

    // Search & Filters Card — keeps search bar and vertically aligned chip rows neatly grouped
    auto* filterCard = new QFrame(this);
    filterCard->setProperty("card", true);
    auto* filterLayout = new QVBoxLayout(filterCard);
    filterLayout->setContentsMargins(18, 16, 18, 16);
    filterLayout->setSpacing(10);

    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(10);
    m_searchEdit = new QLineEdit(filterCard);
    m_searchEdit->setPlaceholderText(tr("Search articles, exercises, meditations, or online media..."));
    m_searchEdit->setAccessibleName(tr("Search wellness library"));
    searchRow->addWidget(m_searchEdit, 1);

    m_searchBtn = new QPushButton(tr("Search"), filterCard);
    m_searchBtn->setProperty("primary", true);
    m_searchBtn->setCursor(Qt::PointingHandCursor);
    m_searchBtn->setAccessibleName(tr("Search library"));
    searchRow->addWidget(m_searchBtn);

    m_findOnlineBtn = new QPushButton(tr("Find more online"), filterCard);
    m_findOnlineBtn->setCursor(Qt::PointingHandCursor);
    m_findOnlineBtn->setAccessibleName(tr("Find more content online from archive.org"));
    m_findOnlineBtn->hide();
    searchRow->addWidget(m_findOnlineBtn);

    m_suggestAiBtn = new QPushButton(tr("Suggest searches"), filterCard);
    m_suggestAiBtn->setCursor(Qt::PointingHandCursor);
    m_suggestAiBtn->setAccessibleName(tr("Suggest safe wellness search queries using local AI"));
    m_suggestAiBtn->hide();
    searchRow->addWidget(m_suggestAiBtn);
    filterLayout->addLayout(searchRow);

    // AI search suggestion chips row (click populates search bar without auto-sending!)
    m_suggestionChipsRow = new QWidget(filterCard);
    m_suggestionChipsRow->setProperty("transparent", true);
    m_suggestionChipsLayout = new QHBoxLayout(m_suggestionChipsRow);
    m_suggestionChipsLayout->setContentsMargins(0, 0, 0, 0);
    m_suggestionChipsLayout->setSpacing(8);
    m_suggestionChipsRow->hide();
    filterLayout->addWidget(m_suggestionChipsRow);

    // Category chips — fixed label column width so Category & Format chips align vertically!
    constexpr int kFilterLabelWidth = 78;
    m_categoryGroup = new QButtonGroup(this);
    m_categoryGroup->setExclusive(true);
    auto* catRow = new QHBoxLayout();
    catRow->setSpacing(8);
    auto* catLbl = new QLabel(tr("Category:"), filterCard);
    catLbl->setProperty("role", QStringLiteral("sectionLabel"));
    catLbl->setFixedWidth(kFilterLabelWidth);
    catRow->addWidget(catLbl);

    const QStringList categories = {
        QStringLiteral("All"),
        QStringLiteral("Stress Relief"),
        QStringLiteral("Anxiety"),
        QStringLiteral("Motivation"),
        QStringLiteral("Mindfulness")
    };
    for (int i = 0; i < categories.size(); ++i) {
        auto* btn = new QPushButton(categories[i], filterCard);
        btn->setCheckable(true);
        btn->setProperty("chip", true);
        btn->setProperty("filterValue", categories[i]);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(tr("Category filter: %1").arg(categories[i]));
        if (i == 0) {
            btn->setChecked(true);
        }
        m_categoryGroup->addButton(btn, i);
        catRow->addWidget(btn);
    }
    catRow->addStretch(1);
    filterLayout->addLayout(catRow);

    // Type chips
    m_typeGroup = new QButtonGroup(this);
    m_typeGroup->setExclusive(true);
    auto* typeRow = new QHBoxLayout();
    typeRow->setSpacing(8);
    auto* typeLbl = new QLabel(tr("Format:"), filterCard);
    typeLbl->setProperty("role", QStringLiteral("sectionLabel"));
    typeLbl->setFixedWidth(kFilterLabelWidth);
    typeRow->addWidget(typeLbl);

    const QStringList types = {
        QStringLiteral("All"),
        QStringLiteral("Articles"),
        QStringLiteral("Exercises"),
        QStringLiteral("Meditations"),
        QStringLiteral("Video"),
        QStringLiteral("Audio")
    };
    for (int i = 0; i < types.size(); ++i) {
        auto* btn = new QPushButton(types[i], filterCard);
        btn->setCheckable(true);
        btn->setProperty("chip", true);
        btn->setProperty("filterValue", types[i]);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(tr("Format filter: %1").arg(types[i]));
        if (i == 0) {
            btn->setChecked(true);
        }
        m_typeGroup->addButton(btn, i);
        typeRow->addWidget(btn);
    }
    typeRow->addStretch(1);
    filterLayout->addLayout(typeRow);

    m_statusBannerLabel = new QLabel(filterCard);
    m_statusBannerLabel->setProperty("role", QStringLiteral("muted"));
    m_statusBannerLabel->setWordWrap(true);
    m_statusBannerLabel->hide();
    filterLayout->addWidget(m_statusBannerLabel);

    root->addWidget(filterCard);

    // Main split view: Lists card on left, Reader + Player on right
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    auto* leftCard = new QFrame(splitter);
    leftCard->setProperty("card", true);
    auto* leftLayout = new QVBoxLayout(leftCard);
    leftLayout->setContentsMargins(18, 16, 18, 16);
    leftLayout->setSpacing(10);

    auto* recLbl = new QLabel(tr("Recommended for Your Mood"), leftCard);
    recLbl->setProperty("role", QStringLiteral("cardTitle"));
    leftLayout->addWidget(recLbl);

    m_recommendedView = new QListView(leftCard);
    m_recommendedView->setProperty("embedded", true);
    m_recommendedView->setModel(m_recommendedModel);
    m_recommendedView->setFixedHeight(140);
    m_recommendedView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_recommendedView->setAccessibleName(tr("Recommended wellness items"));
    leftLayout->addWidget(m_recommendedView);

    auto* resHeaderRow = new QHBoxLayout();
    resHeaderRow->setSpacing(8);
    auto* resLbl = new QLabel(tr("Library Items"), leftCard);
    resLbl->setProperty("role", QStringLiteral("cardTitle"));
    resHeaderRow->addWidget(resLbl, 1);
    m_favoriteBtn = new QPushButton(tr("Toggle Favorite"), leftCard);
    m_favoriteBtn->setCursor(Qt::PointingHandCursor);
    m_favoriteBtn->setAccessibleName(tr("Toggle favorite on selected item"));
    resHeaderRow->addWidget(m_favoriteBtn);
    leftLayout->addLayout(resHeaderRow);

    m_resultsView = new QListView(leftCard);
    m_resultsView->setProperty("embedded", true);
    m_resultsView->setModel(m_resultsModel);
    m_resultsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_resultsView->setAccessibleName(tr("Library search results"));
    leftLayout->addWidget(m_resultsView, 1);

    auto* rightPane = new QWidget(splitter);
    rightPane->setProperty("transparent", true);
    auto* rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(6, 0, 0, 0);
    rightLayout->setSpacing(14);

    m_articleViewer = new QTextBrowser(rightPane);
    m_articleViewer->setOpenExternalLinks(false);
    m_articleViewer->setAccessibleName(tr("Wellness article reader"));
    m_articleViewer->setHtml(
        tr("<p style='color:#64748B;'>Select an article, exercise, meditation, or media item on the left to open it here.</p>"));
    rightLayout->addWidget(m_articleViewer, 1);

    auto* playerCard = new QFrame(rightPane);
    playerCard->setProperty("card", true);
    auto* playerCardLayout = new QVBoxLayout(playerCard);
    playerCardLayout->setContentsMargins(6, 6, 6, 6);
    m_playerWidget = new PlayerWidget(playerCard);
    playerCardLayout->addWidget(m_playerWidget);
    rightLayout->addWidget(playerCard);

    splitter->addWidget(leftCard);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    root->addWidget(splitter, 1);

    auto repolishBtn = [](QAbstractButton* b, bool) {
        if (b) {
            b->style()->unpolish(b);
            b->style()->polish(b);
            b->update();
        }
    };
    connect(m_categoryGroup, &QButtonGroup::buttonToggled, this, repolishBtn);
    connect(m_typeGroup, &QButtonGroup::buttonToggled, this, repolishBtn);

    connect(m_categoryGroup, &QButtonGroup::idClicked, this, [this](int) { onCategoryOrTypeChanged(); });
    connect(m_typeGroup, &QButtonGroup::idClicked, this, [this](int) { onCategoryOrTypeChanged(); });
    connect(m_searchBtn, &QPushButton::clicked, this, &LibraryWidget::onSearchSubmitted);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, &LibraryWidget::onSearchSubmitted);
    connect(m_findOnlineBtn, &QPushButton::clicked, this, &LibraryWidget::onFindMoreOnlineClicked);
    connect(m_suggestAiBtn, &QPushButton::clicked, this, &LibraryWidget::onSuggestSearchesClicked);
    connect(m_recommendedView, &QListView::activated, this, &LibraryWidget::onItemActivated);
    connect(m_recommendedView, &QListView::clicked, this, &LibraryWidget::onItemActivated);
    connect(m_resultsView, &QListView::activated, this, &LibraryWidget::onItemActivated);
    connect(m_resultsView, &QListView::clicked, this, &LibraryWidget::onItemActivated);
    connect(m_favoriteBtn, &QPushButton::clicked, this, &LibraryWidget::onToggleFavoriteSelected);

    connect(m_articleViewer, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme().isEmpty() || url.scheme() == QStringLiteral("qrc")) {
            return;
        }
        const auto res = QMessageBox::question(
            this,
            tr("Open External Link"),
            tr("Open this external link in your web browser?\n\n%1").arg(url.toString()),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (res == QMessageBox::Yes) {
            QDesktopServices::openUrl(url);
        }
    });

    if (m_archiveService) {
        connect(m_archiveService, &ArchiveService::searchFinished, this,
                [this](const ArchiveSearchPage& page, const QString& categoryTag) {
                    QVector<UnifiedContentItem> items;

                    // When Format is "All" and we're on page 1, include matching curated offline guides at the top
                    const QString type = m_typeGroup->checkedButton()
                                             ? m_typeGroup->checkedButton()->property("filterValue").toString()
                                             : QStringLiteral("All");
                    const QString query = m_searchEdit->text().trimmed();
                    if (m_onlinePage == 1 && type == QStringLiteral("All") && m_contentRepo) {
                        const auto offlineMatches = RecommendationService::buildOfflineFeed(
                            m_localItems, *m_contentRepo, categoryTag, QStringLiteral("All"), query);
                        for (const auto& loc : offlineMatches) {
                            if (!loc.isOnline && !loc.isSavedOfflineStub) {
                                items.append(loc);
                            }
                        }
                    }

                    int onlineAdded = 0;
                    for (const auto& raw : page.items) {
                        CachedContentItem item = raw;
                        if (item.category.isEmpty() && categoryTag != QStringLiteral("All")) {
                            item.category = categoryTag;
                        }
                        if (m_contentRepo) {
                            item.isFavorite = m_contentRepo->isFavorite(item.identifier);
                            m_contentRepo->upsertCachedContent(item);
                        }
                        UnifiedContentItem u = cachedToUnified(item);
                        u.isSavedOfflineStub = false;
                        items.append(u);
                        ++onlineAdded;
                        m_archiveService->requestThumbnail(item.identifier);
                    }
                    m_resultsModel->setItems(items);
                    m_statusBannerLabel->setText(
                        onlineAdded == 0
                            ? tr("No archive.org items matched your query (%1 total found). Try broader terms.").arg(page.numFound)
                            : tr("Showing %1 online results from archive.org (page %2 of %3 total matches). Click any item to stream.")
                                  .arg(onlineAdded)
                                  .arg(m_onlinePage)
                                  .arg(page.numFound));
                    m_statusBannerLabel->show();
                });

        connect(m_archiveService, &ArchiveService::searchFailed, this,
                [this](const QString& errorMessage) {
                    m_statusBannerLabel->setText(
                        tr("Could not reach archive.org (%1). Showing offline wellness library.").arg(errorMessage));
                    m_statusBannerLabel->show();
                    if (m_contentRepo) {
                        const QString category = m_categoryGroup->checkedButton()
                                                     ? m_categoryGroup->checkedButton()->property("filterValue").toString()
                                                     : QStringLiteral("All");
                        const QString type = m_typeGroup->checkedButton()
                                                 ? m_typeGroup->checkedButton()->property("filterValue").toString()
                                                 : QStringLiteral("All");
                        m_resultsModel->setItems(
                            RecommendationService::buildOfflineFeed(m_localItems, *m_contentRepo, category, type, m_searchEdit->text().trimmed()));
                    }
                });

        connect(m_archiveService, &ArchiveService::mediaResolved, this,
                [this](const ArchiveResolvedMedia& resolved) {
                    if (resolved.identifier != m_pendingPlayIdentifier) {
                        return;
                    }
                    bool isVideo = false;
                    if (m_contentRepo) {
                        if (auto existing = m_contentRepo->findCached(resolved.identifier)) {
                            CachedContentItem updated = *existing;
                            updated.mediaUrl = resolved.downloadUrl.toString();
                            m_contentRepo->upsertCachedContent(updated);
                            isVideo = (updated.mediaType == QStringLiteral("movies"));
                        }
                    }
                    m_statusBannerLabel->hide();
                    m_playerWidget->playStream(resolved.downloadUrl, m_pendingPlayTitle, isVideo);
                    m_pendingPlayIdentifier.clear();
                });

        connect(m_archiveService, &ArchiveService::mediaResolveFailed, this,
                [this](const QString& identifier, const QString& errorMessage) {
                    if (identifier != m_pendingPlayIdentifier) {
                        return;
                    }
                    m_pendingPlayIdentifier.clear();
                    m_statusBannerLabel->setText(tr("Unable to resolve playable stream: %1").arg(errorMessage));
                    m_statusBannerLabel->show();
                });

        connect(m_archiveService, &ArchiveService::thumbnailReady, m_resultsModel,
                &ContentResultsModel::notifyThumbnailUpdated);
    }

    if (m_aiService) {
        connect(m_aiService, &AIService::searchSuggestionsFinished, this,
                [this](quint64 reqId, const QStringList& queries) {
                    if (reqId != m_pendingSuggestReqId) {
                        return;
                    }
                    m_pendingSuggestReqId = 0;
                    m_suggestAiBtn->setEnabled(true);
                    clearSuggestionChips();
                    if (queries.isEmpty()) {
                        return;
                    }
                    for (const QString& q : queries) {
                        auto* chip = new QPushButton(q, m_suggestionChipsRow);
                        chip->setProperty("chip", true);
                        chip->setCursor(Qt::PointingHandCursor);
                        chip->setAccessibleName(tr("Use suggested search: %1").arg(q));
                        connect(chip, &QPushButton::clicked, this, [this, q]() {
                            m_searchEdit->setText(q);
                            m_searchEdit->setFocus();
                        });
                        m_suggestionChipsLayout->addWidget(chip);
                    }
                    m_suggestionChipsLayout->addStretch(1);
                    m_suggestionChipsRow->show();
                });

        connect(m_aiService, &AIService::requestFailed, this,
                [this](quint64 reqId, const QString& err) {
                    if (reqId != m_pendingSuggestReqId) {
                        return;
                    }
                    m_pendingSuggestReqId = 0;
                    m_suggestAiBtn->setEnabled(true);
                    m_statusBannerLabel->setText(tr("Could not suggest searches: %1").arg(err));
                    m_statusBannerLabel->show();
                });
    }

    if (m_settingsRepo) {
        connect(m_settingsRepo, &SettingsRepository::settingChanged, this, [this](const QString& key) {
            if (key == QStringLiteral("online_content_enabled") || key == QStringLiteral("ai_enabled")) {
                refreshLibrary();
            }
        });
    }
}

void LibraryWidget::refreshLibrary()
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    const bool aiReady = m_settingsRepo && m_settingsRepo->aiEnabled() && m_aiService && m_aiService->isModelReadyOnDisk();

    m_disclosureBanner->setVisible(online);
    m_enableOnlineBanner->setVisible(!online);
    m_findOnlineBtn->setVisible(online);
    m_suggestAiBtn->setVisible(online && aiReady);
    if (!online || !aiReady) {
        clearSuggestionChips();
    }

    QString latestMoodKey;
    if (m_moodRepo) {
        if (auto latest = m_moodRepo->latest()) {
            latestMoodKey = latest->moodKey;
        }
    }

    if (m_contentRepo) {
        m_recommendedModel->setItems(
            RecommendationService::recommendLocalContent(latestMoodKey, m_localItems, *m_contentRepo));
    }

    onCategoryOrTypeChanged();
}

QString LibraryWidget::currentMediaTypeFilter() const
{
    const QString type = m_typeGroup->checkedButton()
                             ? m_typeGroup->checkedButton()->property("filterValue").toString()
                             : QStringLiteral("All");
    if (type == QStringLiteral("Audio")) {
        return QStringLiteral("audio");
    }
    if (type == QStringLiteral("Video")) {
        return QStringLiteral("movies");
    }
    return QString();
}

void LibraryWidget::onEnableOnlineContentClicked()
{
    if (!m_settingsRepo) {
        return;
    }
    m_settingsRepo->setOnlineContentEnabled(true);
    refreshLibrary();
    onFindMoreOnlineClicked();
}

void LibraryWidget::filterToAudio()
{
    for (auto* btn : m_typeGroup->buttons()) {
        if (btn->property("filterValue").toString() == QStringLiteral("Audio")) {
            btn->setChecked(true);
            break;
        }
    }
    onCategoryOrTypeChanged();
}

void LibraryWidget::onCategoryOrTypeChanged()
{
    if (!m_contentRepo) {
        return;
    }

    const QString category = m_categoryGroup->checkedButton()
                                 ? m_categoryGroup->checkedButton()->property("filterValue").toString()
                                 : QStringLiteral("All");
    const QString type = m_typeGroup->checkedButton()
                             ? m_typeGroup->checkedButton()->property("filterValue").toString()
                             : QStringLiteral("All");
    const QString query = m_searchEdit->text().trimmed();
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    const bool wantsOnlineMedia = (type == QStringLiteral("Video") || type == QStringLiteral("Audio"));

    // Auto-search archive.org immediately when user picks Audio or Video while online search is enabled!
    if (wantsOnlineMedia && online && m_archiveService) {
        m_onlinePage = 1;
        m_lastOnlineTerms = query.isEmpty() ? ArchiveService::fixedQueryForCategory(category) : query;
        m_lastOnlineCategory = category;
        m_lastOnlineMediaFilter = currentMediaTypeFilter();
        m_statusBannerLabel->setText(tr("Searching archive.org for %1…").arg(type.toLower()));
        m_statusBannerLabel->show();
        m_archiveService->search(m_lastOnlineTerms, category, m_onlinePage, m_lastOnlineMediaFilter);
        return;
    }

    if (wantsOnlineMedia && !online) {
        m_statusBannerLabel->setText(
            tr("Audio & Video streaming comes from archive.org. Click 'Enable Internet Archive Search' above to browse online media."));
        m_statusBannerLabel->show();
    } else {
        m_statusBannerLabel->hide();
    }

    m_resultsModel->setItems(
        RecommendationService::buildOfflineFeed(m_localItems, *m_contentRepo, category, type, query));
}

void LibraryWidget::onSearchSubmitted()
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    const QString query = m_searchEdit->text().trimmed();
    const QString type = m_typeGroup->checkedButton()
                             ? m_typeGroup->checkedButton()->property("filterValue").toString()
                             : QStringLiteral("All");
    const QString category = m_categoryGroup->checkedButton()
                                 ? m_categoryGroup->checkedButton()->property("filterValue").toString()
                                 : QStringLiteral("All");

    const bool isOfflineOnlyFormat =
        (type == QStringLiteral("Articles") || type == QStringLiteral("Exercises") || type == QStringLiteral("Meditations"));
    if (online && m_archiveService && !isOfflineOnlyFormat) {
        m_onlinePage = 1;
        m_lastOnlineTerms = query.isEmpty() ? ArchiveService::fixedQueryForCategory(category) : query;
        m_lastOnlineCategory = category;
        m_lastOnlineMediaFilter = currentMediaTypeFilter();
        m_statusBannerLabel->setText(tr("Searching archive.org…"));
        m_statusBannerLabel->show();
        m_archiveService->search(m_lastOnlineTerms, category, m_onlinePage, m_lastOnlineMediaFilter);
        return;
    }

    m_statusBannerLabel->hide();
    onCategoryOrTypeChanged();
}

void LibraryWidget::onFindMoreOnlineClicked()
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (!online || !m_archiveService) {
        return;
    }
    const QString category = m_categoryGroup->checkedButton()
                                 ? m_categoryGroup->checkedButton()->property("filterValue").toString()
                                 : QStringLiteral("All");
    const QString query = m_searchEdit->text().trimmed();
    const QString effectiveTerms = query.isEmpty() ? ArchiveService::fixedQueryForCategory(category) : query;
    const QString mediaFilter = currentMediaTypeFilter();

    if (effectiveTerms == m_lastOnlineTerms && category == m_lastOnlineCategory
        && mediaFilter == m_lastOnlineMediaFilter) {
        ++m_onlinePage;
    } else {
        m_onlinePage = 1;
        m_lastOnlineTerms = effectiveTerms;
        m_lastOnlineCategory = category;
        m_lastOnlineMediaFilter = mediaFilter;
    }

    m_statusBannerLabel->setText(tr("Loading %1 media from archive.org (page %2)…").arg(category).arg(m_onlinePage));
    m_statusBannerLabel->show();
    m_archiveService->search(effectiveTerms, category, m_onlinePage, mediaFilter);
}

void LibraryWidget::onSuggestSearchesClicked()
{
    if (!m_aiService || !m_settingsRepo || !m_settingsRepo->onlineContentEnabled()
        || !m_settingsRepo->aiEnabled() || !m_aiService->isModelReadyOnDisk()) {
        return;
    }

    const QString category = m_categoryGroup->checkedButton()
                                 ? m_categoryGroup->checkedButton()->property("filterValue").toString()
                                 : QStringLiteral("Mindfulness");
    m_suggestAiBtn->setEnabled(false);
    m_pendingSuggestReqId = m_aiService->requestSearchSuggestions(category);
}

void LibraryWidget::onItemActivated(const QModelIndex& index)
{
    if (!index.isValid()) {
        return;
    }
    const UnifiedContentItem item = index.data(ContentResultsModel::FullItemRole).value<UnifiedContentItem>();
    if (!item.isOnline && !item.isSavedOfflineStub) {
        openLocalArticle(item);
    } else {
        openOnlineItem(item);
    }
}

void LibraryWidget::openLocalArticle(const UnifiedContentItem& item)
{
    if (m_contentRepo) {
        m_contentRepo->recordView(QStringLiteral("local"), item.idOrIdentifier);
    }
    QFile f(item.resourceOrMediaUrl);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_articleViewer->setHtml(
            tr("<h2>%1</h2><p>%2</p>").arg(item.title.toHtmlEscaped(), item.summaryOrDescription.toHtmlEscaped()));
        return;
    }
    const QString html = QString::fromUtf8(f.readAll());
    m_articleViewer->setHtml(html);
}

void LibraryWidget::openOnlineItem(const UnifiedContentItem& item)
{
    if (m_contentRepo) {
        m_contentRepo->recordView(QStringLiteral("ia"), item.idOrIdentifier);
    }

    const QString archivePageUrl =
        QStringLiteral("https://archive.org/details/%1")
            .arg(QString::fromUtf8(QUrl::toPercentEncoding(item.idOrIdentifier)));
    const QString licenseLink = item.licenseUrl.isEmpty()
                                    ? QString()
                                    : QStringLiteral(" • <a href=\"%1\">License</a>").arg(item.licenseUrl.toHtmlEscaped());
    m_articleViewer->setHtml(
        QStringLiteral("<h2>%1</h2><p>%2</p><p><small>Source: <a href=\"%3\">Internet Archive (%4)</a>%5</small></p>")
            .arg(item.title.toHtmlEscaped(),
                 item.summaryOrDescription.toHtmlEscaped(),
                 archivePageUrl,
                 item.idOrIdentifier.toHtmlEscaped(),
                 licenseLink));

    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (!online) {
        m_statusBannerLabel->setText(
            tr("Online content is disabled in Settings. Enable Online Content to stream this item."));
        m_statusBannerLabel->show();
        return;
    }

    if (m_archiveService) {
        m_pendingPlayIdentifier = item.idOrIdentifier;
        m_pendingPlayTitle = item.title;
        m_statusBannerLabel->setText(tr("Resolving media stream from archive.org..."));
        m_statusBannerLabel->show();
        m_archiveService->resolveMediaUrl(item.idOrIdentifier, item.mediaType);
    }
}

void LibraryWidget::onToggleFavoriteSelected()
{
    if (!m_contentRepo) {
        return;
    }
    const QModelIndex idx = m_resultsView->currentIndex();
    if (!idx.isValid()) {
        return;
    }
    const UnifiedContentItem item = idx.data(ContentResultsModel::FullItemRole).value<UnifiedContentItem>();
    if (!item.isOnline && !item.isSavedOfflineStub) {
        QMessageBox::information(this, tr("Favorites"), tr("Favorites can be toggled on online/cached archive.org media items."));
        return;
    }

    if (!m_contentRepo->findCached(item.idOrIdentifier).has_value()) {
        CachedContentItem cached;
        cached.identifier = item.idOrIdentifier;
        cached.title = item.title;
        cached.description = item.summaryOrDescription;
        cached.mediaType = item.mediaType.isEmpty() ? QStringLiteral("audio") : item.mediaType;
        cached.category = item.category;
        cached.mediaUrl = item.resourceOrMediaUrl;
        cached.licenseUrl = item.licenseUrl;
        if (item.durationOrReadingSec > 0) {
            cached.runtimeSec = item.durationOrReadingSec;
        }
        cached.isFavorite = !item.isFavorite;
        cached.cachedAt = currentUtcMs();
        m_contentRepo->upsertCachedContent(cached);
    } else {
        m_contentRepo->setFavorite(item.idOrIdentifier, !item.isFavorite);
    }

    m_resultsModel->updateFavoriteState(item.idOrIdentifier, !item.isFavorite);
}

void LibraryWidget::clearSuggestionChips()
{
    while (QLayoutItem* item = m_suggestionChipsLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
    m_suggestionChipsRow->hide();
}

void LibraryWidget::clearForLock()
{
    if (m_playerWidget) {
        m_playerWidget->stopAndClear();
    }
    m_articleViewer->clear();
    m_resultsModel->clearForLock();
    m_recommendedModel->clearForLock();
    clearSuggestionChips();
    m_searchEdit->clear();
    m_statusBannerLabel->hide();
    m_statusBannerLabel->clear();
    m_pendingPlayIdentifier.clear();
    m_pendingPlayTitle.clear();
    m_pendingSuggestReqId = 0;
}

} // namespace moodboost
