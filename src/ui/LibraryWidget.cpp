// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryWidget.h"

#include "services/RecommendationService.h"

#include <QDesktopServices>
#include <QMessageBox>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>

namespace moodboost {

namespace {

QString displayTypeForMediaType(const QString& mediaType)
{
    if (mediaType == QLatin1String("movies")) {
        return QStringLiteral("Video");
    }
    if (mediaType == QLatin1String("texts")) {
        return QStringLiteral("Book / Text");
    }
    return QStringLiteral("Audio");
}

UnifiedContentItem cachedToUnified(const CachedContentItem& c, bool isOfflineStub = false)
{
    UnifiedContentItem u;
    u.isOnline = true;
    u.isSavedOfflineStub = isOfflineStub;
    u.idOrIdentifier = c.identifier;
    u.title = c.title;
    u.summaryOrDescription = c.description;
    u.category = c.category.isEmpty() ? QStringLiteral("Mindfulness") : c.category;
    u.mediaType = c.mediaType.isEmpty() ? QStringLiteral("audio") : c.mediaType;
    u.type = displayTypeForMediaType(u.mediaType);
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
    m_resultsModel = new ContentResultsModel(this);
    m_favoritesModel = new ContentResultsModel(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 24);
    root->setSpacing(16);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(4);
    auto* titleLbl = new QLabel(tr("Wellness Library (Internet Archive)"), this);
    titleLbl->setProperty("role", QStringLiteral("pageTitle"));
    headerCol->addWidget(titleLbl);

    auto* subLbl = new QLabel(
        tr("Search and enjoy open-license books, quotes, songs, motivational speeches, meditations, and videos directly from archive.org."),
        this);
    subLbl->setProperty("role", QStringLiteral("muted"));
    subLbl->setWordWrap(true);
    headerCol->addWidget(subLbl);
    root->addLayout(headerCol);

    // Online IP disclosure banner
    m_disclosureBanner = new QFrame(this);
    m_disclosureBanner->setObjectName(QStringLiteral("BannerInfo"));
    m_disclosureBanner->hide();
    auto* dlLayout = new QHBoxLayout(m_disclosureBanner);
    dlLayout->setContentsMargins(16, 10, 16, 10);
    auto* discText = new QLabel(
        tr("Internet Archive connected: searches, book excerpts, and media playback connect directly to archive.org."),
        m_disclosureBanner);
    discText->setWordWrap(true);
    dlLayout->addWidget(discText);
    root->addWidget(m_disclosureBanner);

    // Inline 1-click re-enable banner if user disabled Internet Archive in Settings
    m_enableOnlineBanner = new QFrame(this);
    m_enableOnlineBanner->setObjectName(QStringLiteral("BannerInfo"));
    m_enableOnlineBanner->hide();
    auto* eoLayout = new QHBoxLayout(m_enableOnlineBanner);
    eoLayout->setContentsMargins(16, 10, 16, 10);
    eoLayout->setSpacing(12);
    auto* eoLbl = new QLabel(
        tr("Internet Archive access is currently turned off in Settings. Enable it to browse books, quotes, songs, motivational speeches, and videos from archive.org."),
        m_enableOnlineBanner);
    eoLbl->setWordWrap(true);
    eoLayout->addWidget(eoLbl, 1);
    auto* enableOnlineBtn = new QPushButton(tr("Enable Internet Archive"), m_enableOnlineBanner);
    enableOnlineBtn->setProperty("primary", true);
    enableOnlineBtn->setCursor(Qt::PointingHandCursor);
    connect(enableOnlineBtn, &QPushButton::clicked, this, &LibraryWidget::onEnableOnlineContentClicked);
    eoLayout->addWidget(enableOnlineBtn);
    root->addWidget(m_enableOnlineBanner);

    // Search & Filters Card
    auto* filterCard = new QFrame(this);
    filterCard->setProperty("card", true);
    auto* filterLayout = new QVBoxLayout(filterCard);
    filterLayout->setContentsMargins(18, 16, 18, 16);
    filterLayout->setSpacing(10);

    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(10);
    m_searchEdit = new QLineEdit(filterCard);
    m_searchEdit->setPlaceholderText(tr("Search books, quotes, songs, motivational speeches, or videos on archive.org..."));
    m_searchEdit->setAccessibleName(tr("Search Internet Archive library"));
    searchRow->addWidget(m_searchEdit, 1);

    m_searchBtn = new QPushButton(tr("Search"), filterCard);
    m_searchBtn->setProperty("primary", true);
    m_searchBtn->setCursor(Qt::PointingHandCursor);
    m_searchBtn->setAccessibleName(tr("Search Internet Archive"));
    searchRow->addWidget(m_searchBtn);

    m_nextPageBtn = new QPushButton(tr("Next Page"), filterCard);
    m_nextPageBtn->setCursor(Qt::PointingHandCursor);
    m_nextPageBtn->setAccessibleName(tr("Load next page of archive.org results"));
    searchRow->addWidget(m_nextPageBtn);

    m_suggestAiBtn = new QPushButton(tr("Suggest searches"), filterCard);
    m_suggestAiBtn->setCursor(Qt::PointingHandCursor);
    m_suggestAiBtn->setAccessibleName(tr("Suggest safe wellness search queries using local AI"));
    m_suggestAiBtn->hide();
    searchRow->addWidget(m_suggestAiBtn);
    filterLayout->addLayout(searchRow);

    // AI search suggestion chips row
    m_suggestionChipsRow = new QWidget(filterCard);
    m_suggestionChipsRow->setProperty("transparent", true);
    m_suggestionChipsLayout = new QHBoxLayout(m_suggestionChipsRow);
    m_suggestionChipsLayout->setContentsMargins(0, 0, 0, 0);
    m_suggestionChipsLayout->setSpacing(8);
    m_suggestionChipsRow->hide();
    filterLayout->addWidget(m_suggestionChipsRow);

    // Category chips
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
        QStringLiteral("Mindfulness"),
        QStringLiteral("Quotes & Wisdom")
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

    // Format chips (100% Internet Archive content types)
    m_typeGroup = new QButtonGroup(this);
    m_typeGroup->setExclusive(true);
    auto* typeRow = new QHBoxLayout();
    typeRow->setSpacing(8);
    auto* typeLbl = new QLabel(tr("Format:"), filterCard);
    typeLbl->setProperty("role", QStringLiteral("sectionLabel"));
    typeLbl->setFixedWidth(kFilterLabelWidth);
    typeRow->addWidget(typeLbl);

    const QStringList formats = {
        QStringLiteral("All"),
        QStringLiteral("Books & Quotes"),
        QStringLiteral("Songs & Audio"),
        QStringLiteral("Speeches & Talks"),
        QStringLiteral("Videos")
    };
    for (int i = 0; i < formats.size(); ++i) {
        auto* btn = new QPushButton(formats[i], filterCard);
        btn->setCheckable(true);
        btn->setProperty("chip", true);
        btn->setProperty("filterValue", formats[i]);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(tr("Format filter: %1").arg(formats[i]));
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

    // Main split view: Favorites + Internet Archive Results on left, Reader + Player on right
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    auto* leftCard = new QFrame(splitter);
    leftCard->setProperty("card", true);
    auto* leftLayout = new QVBoxLayout(leftCard);
    leftLayout->setContentsMargins(18, 16, 18, 16);
    leftLayout->setSpacing(10);

    auto* favLbl = new QLabel(tr("Saved Favorites"), leftCard);
    favLbl->setProperty("role", QStringLiteral("cardTitle"));
    leftLayout->addWidget(favLbl);

    m_favoritesView = new QListView(leftCard);
    m_favoritesView->setProperty("embedded", true);
    m_favoritesView->setModel(m_favoritesModel);
    m_favoritesView->setIconSize(QSize(44, 44));
    m_favoritesView->setSpacing(3);
    m_favoritesView->setUniformItemSizes(true);
    m_favoritesView->setFixedHeight(144);
    m_favoritesView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_favoritesView->setAccessibleName(tr("Saved favorite Internet Archive items"));
    leftLayout->addWidget(m_favoritesView);

    auto* resHeaderRow = new QHBoxLayout();
    resHeaderRow->setSpacing(8);
    auto* resLbl = new QLabel(tr("Internet Archive Results"), leftCard);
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
    m_resultsView->setIconSize(QSize(48, 48));
    m_resultsView->setSpacing(3);
    m_resultsView->setUniformItemSizes(true);
    m_resultsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_resultsView->setAccessibleName(tr("Internet Archive search results"));
    leftLayout->addWidget(m_resultsView, 1);

    auto* rightPane = new QWidget(splitter);
    rightPane->setProperty("transparent", true);
    auto* rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(6, 0, 0, 0);
    rightLayout->setSpacing(14);

    m_articleViewer = new QTextBrowser(rightPane);
    m_articleViewer->setOpenExternalLinks(false);
    m_articleViewer->setAccessibleName(tr("Internet Archive book reader and item details"));
    m_articleViewer->setHtml(
        tr("<p>Select any book, quote collection, song, motivational speech, or video on the left to read or stream it from archive.org.</p>"));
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
    connect(m_nextPageBtn, &QPushButton::clicked, this, &LibraryWidget::onNextPageClicked);
    connect(m_suggestAiBtn, &QPushButton::clicked, this, &LibraryWidget::onSuggestSearchesClicked);
    connect(m_favoritesView, &QListView::activated, this, &LibraryWidget::onItemActivated);
    connect(m_favoritesView, &QListView::clicked, this, &LibraryWidget::onItemActivated);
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
            tr("Open this link in your web browser?\n\n%1").arg(url.toString()),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (res == QMessageBox::Yes) {
            QDesktopServices::openUrl(url);
        }
    });

    if (m_archiveService) {
        connect(m_archiveService, &ArchiveService::searchFinished, this,
                [this](const ArchiveSearchPage& page, const QString& categoryTag) {
                    m_hasLoadedInitialSearch = true;
                    QVector<UnifiedContentItem> items;
                    items.reserve(page.items.size());
                    QVector<CachedContentItem> toCache;
                    toCache.reserve(page.items.size());
                    for (const auto& raw : page.items) {
                        CachedContentItem item = raw;
                        item.mediaType = ContentRepository::normalizeMediaType(item.mediaType);
                        if (item.category.isEmpty() && categoryTag != QStringLiteral("All")) {
                            item.category = categoryTag;
                        }
                        if (m_contentRepo) {
                            item.isFavorite = m_contentRepo->isFavorite(item.identifier);
                        }
                        toCache.append(item);
                        items.append(cachedToUnified(item, false));
                        m_archiveService->requestThumbnail(item.identifier);
                    }
                    if (m_contentRepo && !toCache.isEmpty()) {
                        m_contentRepo->upsertCachedBatch(toCache);
                    }
                    m_resultsModel->setItems(items);
                    m_statusBannerLabel->setText(
                        items.isEmpty()
                            ? tr("No archive.org items matched your search (%1 total found). Try broader terms.").arg(page.numFound)
                            : tr("Showing %1 items from archive.org (page %2 of %3 total matches). Click any book, speech, song, or video to open.")
                                  .arg(items.size())
                                  .arg(m_onlinePage)
                                  .arg(page.numFound));
                    m_statusBannerLabel->show();
                });

        connect(m_archiveService, &ArchiveService::searchFailed, this,
                [this](const QString& errorMessage) {
                    loadOfflineCachedFallback(
                        tr("Could not reach archive.org (%1). Showing previously cached items from your encrypted vault.")
                            .arg(errorMessage));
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
                    } else if (m_hasActiveItem && m_activeItem.idOrIdentifier == resolved.identifier) {
                        isVideo = (m_activeItem.mediaType == QStringLiteral("movies"));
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

        connect(m_archiveService, &ArchiveService::textContentReady, this,
                [this](const QString& identifier, const QString& excerptText, const QUrl& sourceUrl) {
                    if (identifier != m_pendingTextIdentifier) {
                        return;
                    }
                    m_pendingTextIdentifier.clear();
                    m_statusBannerLabel->hide();

                    const QString escapedText = excerptText.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br/>"));
                    const QString bodyHtml =
                        QStringLiteral("<hr/><p><strong>%1</strong> (<a href=\"%2\">%3</a>)</p>"
                                       "<div style=\"white-space:pre-wrap; line-height:1.5;\">%4</div>")
                            .arg(tr("Text Excerpt from Internet Archive"),
                                 sourceUrl.toString().toHtmlEscaped(),
                                 tr("Open raw text"),
                                 escapedText);
                    if (m_hasActiveItem && m_activeItem.idOrIdentifier == identifier) {
                        renderItemHeaderHtml(m_activeItem, bodyHtml);
                    }
                });

        connect(m_archiveService, &ArchiveService::textContentFailed, this,
                [this](const QString& identifier, const QString& errorMessage) {
                    if (identifier != m_pendingTextIdentifier) {
                        return;
                    }
                    m_pendingTextIdentifier.clear();
                    m_statusBannerLabel->setText(
                        tr("No plain-text excerpt available for this book (%1). Use the Internet Archive link to read it in your browser.")
                            .arg(errorMessage));
                    m_statusBannerLabel->show();
                });

        connect(m_archiveService, &ArchiveService::thumbnailReady, m_resultsModel,
                &ContentResultsModel::notifyThumbnailUpdated);
        connect(m_archiveService, &ArchiveService::thumbnailReady, m_favoritesModel,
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
                m_hasLoadedInitialSearch = false;
                if (isVisible()) {
                    refreshLibrary();
                } else {
                    const bool online = m_settingsRepo->onlineContentEnabled();
                    const bool aiReady = m_settingsRepo->aiEnabled() && m_aiService && m_aiService->isModelReadyOnDisk();
                    m_disclosureBanner->setVisible(online);
                    m_enableOnlineBanner->setVisible(!online);
                    m_nextPageBtn->setVisible(online);
                    m_suggestAiBtn->setVisible(online && aiReady);
                }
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
    m_nextPageBtn->setVisible(online);
    m_suggestAiBtn->setVisible(online && aiReady);
    if (!online || !aiReady) {
        clearSuggestionChips();
    }

    refreshFavoritesList();

    if (!online) {
        loadOfflineCachedFallback(
            tr("Internet Archive is disabled in Settings. Showing previously cached items from your encrypted vault."));
        return;
    }

    if (!m_hasLoadedInitialSearch || m_resultsModel->rowCount() == 0) {
        runOnlineSearch(1);
    }
}

void LibraryWidget::refreshFavoritesList()
{
    if (!m_contentRepo) {
        m_favoritesModel->setItems({});
        return;
    }
    const auto favs = m_contentRepo->fetchAllCached(true);
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    QVector<UnifiedContentItem> items;
    items.reserve(favs.size());
    for (const auto& c : favs) {
        items.append(cachedToUnified(c, true));
        if (online && m_archiveService) {
            m_archiveService->requestThumbnail(c.identifier);
        }
    }
    m_favoritesModel->setItems(items);
}

QString LibraryWidget::currentCategoryFilter() const
{
    return m_categoryGroup->checkedButton()
               ? m_categoryGroup->checkedButton()->property("filterValue").toString()
               : QStringLiteral("All");
}

QString LibraryWidget::currentFormatFilter() const
{
    return m_typeGroup->checkedButton()
               ? m_typeGroup->checkedButton()->property("filterValue").toString()
               : QStringLiteral("All");
}

QString LibraryWidget::currentMediaTypeFilter() const
{
    const QString fmt = currentFormatFilter();
    if (fmt == QLatin1String("Books & Quotes")) {
        return QStringLiteral("texts");
    }
    if (fmt == QLatin1String("Songs & Audio") || fmt == QLatin1String("Speeches & Talks")) {
        return QStringLiteral("audio");
    }
    if (fmt == QLatin1String("Videos")) {
        return QStringLiteral("movies");
    }
    return QString();
}

QString LibraryWidget::effectiveSearchTerms(const QString& userQuery,
                                            const QString& category,
                                            const QString& formatFilter) const
{
    QString base = userQuery.trimmed();
    if (base.isEmpty()) {
        if (category == QLatin1String("All")) {
            QString latestMoodKey;
            if (m_moodRepo) {
                if (auto latest = m_moodRepo->latest()) {
                    latestMoodKey = latest->moodKey;
                }
            }
            if (!latestMoodKey.isEmpty() && formatFilter == QLatin1String("All")) {
                base = ArchiveService::queryForMood(latestMoodKey);
            } else {
                base = ArchiveService::fixedQueryForCategory(category);
            }
        } else {
            base = ArchiveService::fixedQueryForCategory(category);
        }
    }

    if (formatFilter == QLatin1String("Speeches & Talks")
        && !base.contains(QStringLiteral("speech"), Qt::CaseInsensitive)
        && !base.contains(QStringLiteral("talk"), Qt::CaseInsensitive)) {
        return userQuery.trimmed().isEmpty()
                   ? QStringLiteral("%1 OR motivational speech OR inspiring talk").arg(base)
                   : QStringLiteral("%1 speech").arg(base);
    }
    if (formatFilter == QLatin1String("Songs & Audio") && userQuery.trimmed().isEmpty()) {
        return QStringLiteral("%1 OR ambient OR relaxing music OR piano").arg(base);
    }
    if (formatFilter == QLatin1String("Books & Quotes") && userQuery.trimmed().isEmpty()) {
        return QStringLiteral("%1 OR quotes OR wisdom OR philosophy").arg(base);
    }
    return base;
}

void LibraryWidget::runOnlineSearch(int page)
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (!online || !m_archiveService) {
        loadOfflineCachedFallback(
            tr("Internet Archive is disabled in Settings. Showing cached vault items."));
        return;
    }

    const QString category = currentCategoryFilter();
    const QString format = currentFormatFilter();
    const QString mediaFilter = currentMediaTypeFilter();
    const QString query = m_searchEdit->text().trimmed();
    const QString terms = effectiveSearchTerms(query, category, format);

    m_onlinePage = qMax(1, page);
    m_lastOnlineTerms = terms;
    m_lastOnlineCategory = category;
    m_lastOnlineMediaFilter = mediaFilter;

    m_statusBannerLabel->setText(
        tr("Loading %1 from archive.org (page %2)…")
            .arg(format == QLatin1String("All") ? tr("books, audio & video") : format)
            .arg(m_onlinePage));
    m_statusBannerLabel->show();
    m_archiveService->search(terms, category, m_onlinePage, mediaFilter);
}

void LibraryWidget::loadOfflineCachedFallback(const QString& reasonBanner)
{
    if (!reasonBanner.isEmpty()) {
        m_statusBannerLabel->setText(reasonBanner);
        m_statusBannerLabel->show();
    }
    if (!m_contentRepo) {
        m_resultsModel->setItems({});
        return;
    }
    const QString category = currentCategoryFilter();
    const QString fmt = currentFormatFilter();
    QString typeFilter = QStringLiteral("All");
    if (fmt == QLatin1String("Books & Quotes")) {
        typeFilter = QStringLiteral("Book / Text");
    } else if (fmt == QLatin1String("Songs & Audio") || fmt == QLatin1String("Speeches & Talks")) {
        typeFilter = QStringLiteral("Audio");
    } else if (fmt == QLatin1String("Videos")) {
        typeFilter = QStringLiteral("Video");
    }
    m_resultsModel->setItems(
        RecommendationService::buildCachedFeed(*m_contentRepo, category, typeFilter, m_searchEdit->text().trimmed()));
}

void LibraryWidget::onEnableOnlineContentClicked()
{
    if (!m_settingsRepo) {
        return;
    }
    m_settingsRepo->setOnlineContentEnabled(true);
    refreshLibrary();
    runOnlineSearch(1);
}

void LibraryWidget::filterToAudio()
{
    for (auto* btn : m_typeGroup->buttons()) {
        if (btn->property("filterValue").toString() == QLatin1String("Songs & Audio")) {
            btn->setChecked(true);
            break;
        }
    }
    onCategoryOrTypeChanged();
}

void LibraryWidget::openArchiveItem(const CachedContentItem& item)
{
    if (m_contentRepo) {
        CachedContentItem toSave = item;
        toSave.isFavorite = m_contentRepo->isFavorite(item.identifier);
        m_contentRepo->upsertCachedContent(toSave);
        openOnlineItem(cachedToUnified(toSave, false));
    } else {
        openOnlineItem(cachedToUnified(item, false));
    }
}

void LibraryWidget::onCategoryOrTypeChanged()
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (online && m_archiveService) {
        runOnlineSearch(1);
    } else {
        loadOfflineCachedFallback(
            tr("Internet Archive is disabled in Settings. Showing cached items from your encrypted vault."));
    }
}

void LibraryWidget::onSearchSubmitted()
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (online && m_archiveService) {
        runOnlineSearch(1);
    } else {
        loadOfflineCachedFallback(
            tr("Internet Archive is disabled in Settings. Showing matching cached items."));
    }
}

void LibraryWidget::onNextPageClicked()
{
    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    if (!online || !m_archiveService) {
        return;
    }
    runOnlineSearch(m_onlinePage + 1);
}

void LibraryWidget::onSuggestSearchesClicked()
{
    if (!m_aiService || !m_settingsRepo || !m_settingsRepo->onlineContentEnabled()
        || !m_settingsRepo->aiEnabled() || !m_aiService->isModelReadyOnDisk()) {
        return;
    }

    const QString category = currentCategoryFilter();
    m_suggestAiBtn->setEnabled(false);
    m_pendingSuggestReqId = m_aiService->requestSearchSuggestions(category == QLatin1String("All")
                                                                      ? QStringLiteral("Mindfulness")
                                                                      : category);
}

void LibraryWidget::onItemActivated(const QModelIndex& index)
{
    if (!index.isValid()) {
        return;
    }
    const UnifiedContentItem item = index.data(ContentResultsModel::FullItemRole).value<UnifiedContentItem>();
    openOnlineItem(item);
}

void LibraryWidget::renderItemHeaderHtml(const UnifiedContentItem& item, const QString& bodyHtml)
{
    const QString archivePageUrl =
        QStringLiteral("https://archive.org/details/%1")
            .arg(QString::fromUtf8(QUrl::toPercentEncoding(item.idOrIdentifier)));
    const QString licenseLink = item.licenseUrl.isEmpty()
                                    ? QString()
                                    : QStringLiteral(" • <a href=\"%1\">%2</a>")
                                          .arg(item.licenseUrl.toHtmlEscaped(), tr("License"));
    const QString descHtml = item.summaryOrDescription.isEmpty()
                                 ? QString()
                                 : QStringLiteral("<p>%1</p>").arg(item.summaryOrDescription.toHtmlEscaped());
    m_articleViewer->setHtml(
        QStringLiteral("<h2>%1</h2>"
                       "<p><small><strong>%2</strong> • <a href=\"%3\">%4</a>%5</small></p>"
                       "%6%7")
            .arg(item.title.toHtmlEscaped(),
                 item.type.toHtmlEscaped(),
                 archivePageUrl,
                 tr("Open on Internet Archive (%1)").arg(item.idOrIdentifier.toHtmlEscaped()),
                 licenseLink,
                 descHtml,
                 bodyHtml));
}

void LibraryWidget::openOnlineItem(const UnifiedContentItem& item)
{
    m_activeItem = item;
    m_hasActiveItem = true;

    if (m_contentRepo) {
        m_contentRepo->recordView(QStringLiteral("ia"), item.idOrIdentifier);
    }

    const bool online = m_settingsRepo && m_settingsRepo->onlineContentEnabled();
    const bool isTextItem = (item.mediaType == QLatin1String("texts") || item.type == QLatin1String("Book / Text"));

    if (isTextItem) {
        m_pendingPlayIdentifier.clear();
        if (m_playerWidget) {
            m_playerWidget->stopAndClear();
        }
        renderItemHeaderHtml(
            item,
            online ? QStringLiteral("<p><em>%1</em></p>").arg(tr("Loading readable book/text excerpt from archive.org…"))
                   : QStringLiteral("<p><em>%1</em></p>").arg(tr("Enable Internet Archive to load book text from archive.org.")));
        if (!online) {
            m_statusBannerLabel->setText(tr("Internet Archive is disabled in Settings. Enable it to read books and quotes."));
            m_statusBannerLabel->show();
            return;
        }
        if (m_archiveService) {
            m_pendingTextIdentifier = item.idOrIdentifier;
            m_statusBannerLabel->setText(tr("Fetching text excerpt from archive.org…"));
            m_statusBannerLabel->show();
            m_archiveService->fetchReadableText(item.idOrIdentifier);
        }
        return;
    }

    // Audio / Speech / Video item
    m_pendingTextIdentifier.clear();
    renderItemHeaderHtml(item, QString());

    if (!online) {
        m_statusBannerLabel->setText(tr("Internet Archive is disabled in Settings. Enable it to stream audio and video."));
        m_statusBannerLabel->show();
        return;
    }

    if (m_archiveService) {
        m_pendingPlayIdentifier = item.idOrIdentifier;
        m_pendingPlayTitle = item.title;
        m_statusBannerLabel->setText(tr("Resolving media stream from archive.org…"));
        m_statusBannerLabel->show();
        m_archiveService->resolveMediaUrl(item.idOrIdentifier, item.mediaType);
    }
}

void LibraryWidget::onToggleFavoriteSelected()
{
    if (!m_contentRepo) {
        return;
    }
    QModelIndex idx = m_resultsView->currentIndex();
    if (!idx.isValid() && m_favoritesView->currentIndex().isValid()) {
        idx = m_favoritesView->currentIndex();
    }
    if (!idx.isValid()) {
        if (!m_hasActiveItem) {
            return;
        }
    }

    const UnifiedContentItem item =
        idx.isValid() ? idx.data(ContentResultsModel::FullItemRole).value<UnifiedContentItem>() : m_activeItem;
    if (item.idOrIdentifier.isEmpty()) {
        return;
    }

    const bool newFav = !m_contentRepo->isFavorite(item.idOrIdentifier);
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
        cached.isFavorite = newFav;
        cached.cachedAt = currentUtcMs();
        m_contentRepo->upsertCachedContent(cached);
    } else {
        m_contentRepo->setFavorite(item.idOrIdentifier, newFav);
    }

    m_resultsModel->updateFavoriteState(item.idOrIdentifier, newFav);
    refreshFavoritesList();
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
    m_favoritesModel->clearForLock();
    clearSuggestionChips();
    m_searchEdit->clear();
    m_statusBannerLabel->hide();
    m_statusBannerLabel->clear();
    m_pendingPlayIdentifier.clear();
    m_pendingPlayTitle.clear();
    m_pendingTextIdentifier.clear();
    m_hasActiveItem = false;
    m_hasLoadedInitialSearch = false;
    m_pendingSuggestReqId = 0;
}

} // namespace moodboost
