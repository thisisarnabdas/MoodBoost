// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "models/ContentResultsModel.h"
#include "repositories/ContentRepository.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"
#include "services/ArchiveService.h"
#include "ui/PlayerWidget.h"

#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QTextBrowser>
#include <QWidget>

namespace moodboost {

class LibraryWidget : public QWidget {
    Q_OBJECT

public:
    explicit LibraryWidget(ContentRepository* contentRepo,
                           MoodRepository* moodRepo,
                           SettingsRepository* settingsRepo,
                           ArchiveService* archiveService,
                           AIService* aiService,
                           QWidget* parent = nullptr);

    void refreshLibrary();
    void filterToAudio();
    void openArchiveItem(const CachedContentItem& item);
    void clearForLock();

private slots:
    void onCategoryOrTypeChanged();
    void onSearchSubmitted();
    void onNextPageClicked();
    void onEnableOnlineContentClicked();
    void onSuggestSearchesClicked();
    void onItemActivated(const QModelIndex& index);
    void onToggleFavoriteSelected();

private:
    QString currentCategoryFilter() const;
    QString currentFormatFilter() const;
    QString currentMediaTypeFilter() const;
    QString effectiveSearchTerms(const QString& userQuery,
                                 const QString& category,
                                 const QString& formatFilter) const;
    void runOnlineSearch(int page);
    void refreshFavoritesList();
    void loadOfflineCachedFallback(const QString& reasonBanner);
    void openOnlineItem(const UnifiedContentItem& item);
    void renderItemHeaderHtml(const UnifiedContentItem& item, const QString& bodyHtml);
    void clearSuggestionChips();

    ContentRepository* m_contentRepo = nullptr;
    MoodRepository* m_moodRepo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    ArchiveService* m_archiveService = nullptr;
    AIService* m_aiService = nullptr;

    ContentResultsModel* m_resultsModel = nullptr;
    ContentResultsModel* m_favoritesModel = nullptr;

    QFrame* m_disclosureBanner = nullptr;
    QFrame* m_enableOnlineBanner = nullptr;
    QLabel* m_statusBannerLabel = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_searchBtn = nullptr;
    QPushButton* m_nextPageBtn = nullptr;
    QPushButton* m_suggestAiBtn = nullptr;
    QWidget* m_suggestionChipsRow = nullptr;
    QHBoxLayout* m_suggestionChipsLayout = nullptr;

    QButtonGroup* m_categoryGroup = nullptr;
    QButtonGroup* m_typeGroup = nullptr;

    QListView* m_favoritesView = nullptr;
    QListView* m_resultsView = nullptr;
    QPushButton* m_favoriteBtn = nullptr;
    QTextBrowser* m_articleViewer = nullptr;
    PlayerWidget* m_playerWidget = nullptr;

    quint64 m_pendingSuggestReqId = 0;
    int m_onlinePage = 1;
    bool m_hasLoadedInitialSearch = false;
    QString m_lastOnlineTerms;
    QString m_lastOnlineCategory;
    QString m_lastOnlineMediaFilter;
    QString m_pendingPlayIdentifier;
    QString m_pendingPlayTitle;
    QString m_pendingTextIdentifier;
    UnifiedContentItem m_activeItem;
    bool m_hasActiveItem = false;
};

} // namespace moodboost
