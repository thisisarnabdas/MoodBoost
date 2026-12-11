// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>

#include "core/KeyDerivation.h"
#include "core/SecureBuffer.h"
#include "core/Types.h"
#include "core/VaultService.h"
#include "repositories/AchievementRepository.h"
#include "repositories/ContentRepository.h"
#include "repositories/MoodRepository.h"
#include "services/ArchiveService.h"
#include "services/StreakService.h"
#include "services/ThemeService.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QTemporaryDir>
#include <QTime>
#include <QTimeZone>

using namespace moodboost;

namespace {

SecureByteBuffer makeSecret(const char* utf8) {
    QString s = QString::fromUtf8(utf8);
    return secureFromQStringAndClear(s);
}

MoodEntry makeEntryAtLocalTime(const QDate& localDate,
                               const QTime& localTime,
                               int tzOffsetMin,
                               const QString& moodKey,
                               int valence) {
    const QDateTime localDt(localDate, localTime, QTimeZone::fromSecondsAheadOfUtc(tzOffsetMin * 60));
    MoodEntry e;
    e.moodKey = moodKey;
    e.valence = valence;
    e.createdAt = localDt.toMSecsSinceEpoch();
    e.tzOffsetMin = tzOffsetMin;
    return e;
}

QByteArray loadFixtureBytes(const QString& fileName) {
    QStringList candidateDirs;
#ifdef MOODBOOST_TEST_FIXTURES_DIR
    candidateDirs << QString::fromUtf8(MOODBOOST_TEST_FIXTURES_DIR);
#endif
    const QString appDir = QCoreApplication::applicationDirPath();
    candidateDirs << QDir(appDir).filePath(QStringLiteral("fixtures"))
                  << QDir(appDir).filePath(QStringLiteral("../tests/fixtures"))
                  << QDir(appDir).filePath(QStringLiteral("../../tests/fixtures"))
                  << QDir(appDir).filePath(QStringLiteral("../../../tests/fixtures"))
                  << QStringLiteral("tests/fixtures")
                  << QStringLiteral("../tests/fixtures");

    for (const QString& dir : candidateDirs) {
        const QString fullPath = QDir(dir).filePath(fileName);
        QFile file(fullPath);
        if (file.exists() && file.open(QIODevice::ReadOnly)) {
            return file.readAll();
        }
    }
    return {};
}

} // namespace

class TestServicesAndStreaks : public QObject {
    Q_OBJECT

private slots:
    void testStreakAcrossTimeZonesAndDstTransitions();
    void testStreakMilestonesWithEncryptedRepository();
    void testGentleCheckInThreeConsecutiveLowValenceDays();
    void testArchiveSanitizeLuceneTerms();
    void testArchiveParseSearchResponseFixture();
    void testArchiveResolvePlayableMediaFixtures();
    void testContentRepositoryAllMediaTypesAndBatch();
    void testEmbeddedSvgIconsRenderNonEmptyPixels();
    void testLightDarkSwitchPreservesCardTextContrastAndAshWhiteIcons();
};

void TestServicesAndStreaks::testStreakAcrossTimeZonesAndDstTransitions() {
    // Entries logged near UTC midnight across UTC+6 (Dhaka +360), UTC-5 (New York -300),
    // and US spring-forward DST transition (-300 -> -240) at 23:30 local time where UTC date is already tomorrow.
    QVector<MoodEntry> entries;
    entries << makeEntryAtLocalTime(QDate(2026, 3, 6),  QTime(0, 15),  +360, QStringLiteral("calm"),     1); // UTC: 2026-03-05 18:15Z
    entries << makeEntryAtLocalTime(QDate(2026, 3, 7),  QTime(23, 30), -300, QStringLiteral("happy"),    2); // UTC: 2026-03-08 04:30Z
    entries << makeEntryAtLocalTime(QDate(2026, 3, 8),  QTime(23, 30), -240, QStringLiteral("grateful"), 2); // DST day, UTC: 2026-03-09 03:30Z
    entries << makeEntryAtLocalTime(QDate(2026, 3, 9),  QTime(22, 00), -240, QStringLiteral("happy"),    2); // UTC: 2026-03-10 02:00Z
    entries << makeEntryAtLocalTime(QDate(2026, 3, 10), QTime(0, 45),  +360, QStringLiteral("calm"),     1); // UTC: 2026-03-09 18:45Z
    entries << makeEntryAtLocalTime(QDate(2026, 3, 11), QTime(12, 00),   +60, QStringLiteral("neutral"),  0); // UTC: 2026-03-11 11:00Z
    entries << makeEntryAtLocalTime(QDate(2026, 3, 12), QTime(23, 45), -300, QStringLiteral("excited"),  2); // UTC: 2026-03-13 04:45Z

    QCOMPARE(entries[0].localDate(), QDate(2026, 3, 6));
    QCOMPARE(entries[1].localDate(), QDate(2026, 3, 7));
    QCOMPARE(entries[2].localDate(), QDate(2026, 3, 8));
    QCOMPARE(entries[4].localDate(), QDate(2026, 3, 10));
    QCOMPARE(entries[6].localDate(), QDate(2026, 3, 12));

    // Today == 2026-03-12 (logged today) -> 7-day active streak
    {
        const StreakMetrics m = StreakService::calculateMetrics(entries, QDate(2026, 3, 12));
        QCOMPARE(m.currentStreak, 7);
        QCOMPARE(m.longestStreak, 7);
        QCOMPARE(m.totalEntries, 7);
    }

    // Today == 2026-03-13 (no entry today yet, logged yesterday 2026-03-12) -> streak preserved
    {
        const StreakMetrics m = StreakService::calculateMetrics(entries, QDate(2026, 3, 13));
        QCOMPARE(m.currentStreak, 7);
        QCOMPARE(m.longestStreak, 7);
    }

    // Today == 2026-03-14 (yesterday 2026-03-13 missed) -> current streak broken, longest preserved
    {
        const StreakMetrics m = StreakService::calculateMetrics(entries, QDate(2026, 3, 14));
        QCOMPARE(m.currentStreak, 0);
        QCOMPARE(m.longestStreak, 7);
    }
}

void TestServicesAndStreaks::testStreakMilestonesWithEncryptedRepository() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    VaultService vault(tmpDir.path());
    const VaultResult createRes = vault.createVault(
        makeSecret("StreakVaultPass99!"),
        QStringLiteral("StreakUser"),
        KeyDerivation::createMinimumTestParams());
    QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));

    MoodRepository moodRepo(vault.database());
    AchievementRepository achievementRepo(vault.database());
    StreakService streakService;

    // 3 consecutive local days across mixed timezones -> unlocks streak_3, not streak_7
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 10), QTime(0, 30), +360, QStringLiteral("calm"), 1)) > 0);
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 11), QTime(23, 30), -300, QStringLiteral("happy"), 2)) > 0);
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 12), QTime(23, 30), -240, QStringLiteral("grateful"), 2)) > 0);

    const StreakMetrics m3 = streakService.evaluateAndAwardMilestones(moodRepo, achievementRepo, QDate(2026, 3, 12));
    QCOMPARE(m3.currentStreak, 3);
    QVERIFY(achievementRepo.isUnlocked(QStringLiteral("streak_3")));
    QVERIFY(!achievementRepo.isUnlocked(QStringLiteral("streak_7")));

    // Extend to 7 consecutive days -> unlocks streak_7
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 6), QTime(1, 0), +360, QStringLiteral("happy"), 2)) > 0);
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 7), QTime(23, 30), -300, QStringLiteral("happy"), 2)) > 0);
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 8), QTime(23, 30), -240, QStringLiteral("happy"), 2)) > 0);
    QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 3, 9), QTime(12, 0), +60, QStringLiteral("happy"), 2)) > 0);

    const StreakMetrics m7 = streakService.evaluateAndAwardMilestones(moodRepo, achievementRepo, QDate(2026, 3, 12));
    QCOMPARE(m7.currentStreak, 7);
    QCOMPARE(m7.longestStreak, 7);
    QVERIFY(achievementRepo.isUnlocked(QStringLiteral("streak_3")));
    QVERIFY(achievementRepo.isUnlocked(QStringLiteral("streak_7")));
}

void TestServicesAndStreaks::testGentleCheckInThreeConsecutiveLowValenceDays() {
    // 1) Only 2 consecutive low-valence days -> must NOT trigger
    {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        VaultService vault(tmpDir.path());
        QVERIFY(vault.createVault(makeSecret("CheckInPass2026!"), QString(), KeyDerivation::createMinimumTestParams()).ok());
        MoodRepository moodRepo(vault.database());

        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 1), QTime(12, 0), +60, QStringLiteral("sad"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 2), QTime(12, 0), +60, QStringLiteral("anxious"), -2)) > 0);
        QVERIFY(!moodRepo.hasThreeConsecutiveLowValenceLoggedDays(-1.5));
    }

    // 2) 3 low-valence days with a missed calendar day (non-consecutive) -> must NOT trigger
    {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        VaultService vault(tmpDir.path());
        QVERIFY(vault.createVault(makeSecret("CheckInPass2026!"), QString(), KeyDerivation::createMinimumTestParams()).ok());
        MoodRepository moodRepo(vault.database());

        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 1), QTime(12, 0), +60, QStringLiteral("sad"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 3), QTime(12, 0), +60, QStringLiteral("sad"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 4), QTime(12, 0), +60, QStringLiteral("stressed"), -2)) > 0);
        QVERIFY(!moodRepo.hasThreeConsecutiveLowValenceLoggedDays(-1.5));
    }

    // 3) 3 consecutive calendar days where middle day averages > -1.5 -> must NOT trigger
    {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        VaultService vault(tmpDir.path());
        QVERIFY(vault.createVault(makeSecret("CheckInPass2026!"), QString(), KeyDerivation::createMinimumTestParams()).ok());
        MoodRepository moodRepo(vault.database());

        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 10), QTime(12, 0), +60, QStringLiteral("sad"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 11), QTime(9, 0), +60, QStringLiteral("sad"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 11), QTime(18, 0), +60, QStringLiteral("happy"), 2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 12), QTime(12, 0), +60, QStringLiteral("anxious"), -2)) > 0);
        QVERIFY(!moodRepo.hasThreeConsecutiveLowValenceLoggedDays(-1.5));
    }

    // 4) 3 consecutive logged days all averaging <= -1.5 -> MUST trigger
    {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        VaultService vault(tmpDir.path());
        QVERIFY(vault.createVault(makeSecret("CheckInPass2026!"), QString(), KeyDerivation::createMinimumTestParams()).ok());
        MoodRepository moodRepo(vault.database());

        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 10), QTime(12, 0), +60, QStringLiteral("sad"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 11), QTime(12, 0), +60, QStringLiteral("stressed"), -2)) > 0);
        // Day 3 has -2 and -1 => daily average = -1.5 (inclusive threshold <= -1.5)
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 12), QTime(10, 0), +60, QStringLiteral("lonely"), -2)) > 0);
        QVERIFY(moodRepo.insert(makeEntryAtLocalTime(QDate(2026, 5, 12), QTime(20, 0), +60, QStringLiteral("tired"), -1)) > 0);
        QVERIFY(moodRepo.hasThreeConsecutiveLowValenceLoggedDays(-1.5));
    }
}

void TestServicesAndStreaks::testArchiveSanitizeLuceneTerms() {
    const QString raw = QStringLiteral(
        "calm +mindfulness -stress && || ! (anxiety) {sleep} [rest] ^\"peace\"~ *breath? : \\ /");
    const QString sanitized = ArchiveService::sanitizeLuceneTerms(raw);

    const QString forbidden = QStringLiteral("+-&|!(){}[]^\"~*?:\\/");
    for (const QChar ch : forbidden) {
        QVERIFY2(!sanitized.contains(ch), qPrintable(QStringLiteral("Forbidden Lucene char remained: %1").arg(ch)));
    }
    QVERIFY(sanitized.contains(QStringLiteral("calm")));
    QVERIFY(sanitized.contains(QStringLiteral("mindfulness")));
    QVERIFY(sanitized.contains(QStringLiteral("breath")));
}

void TestServicesAndStreaks::testArchiveParseSearchResponseFixture() {
    const QByteArray bytes = loadFixtureBytes(QStringLiteral("ia_search_response.json"));
    QVERIFY2(!bytes.isEmpty(), "Failed to load tests/fixtures/ia_search_response.json");

    ArchiveSearchPage page;
    QString err;
    QVERIFY2(ArchiveService::parseSearchResponse(bytes, page, &err), qPrintable(err));

    QCOMPARE(page.numFound, 3);
    QCOMPARE(page.start, 0);
    QCOMPARE(page.items.size(), 3);

    QCOMPARE(page.items[0].identifier, QStringLiteral("relaxation_nature_sounds"));
    QCOMPARE(page.items[0].title, QStringLiteral("Relaxation Nature Sounds for Inner Peace"));
    QVERIFY(page.items[0].description.contains(QStringLiteral("Soothing ambient nature sounds")));
    QCOMPARE(page.items[0].mediaType, QStringLiteral("audio"));
    QVERIFY(page.items[0].runtimeSec.has_value());
    QCOMPARE(*page.items[0].runtimeSec, 45 * 60);

    QCOMPARE(page.items[1].identifier, QStringLiteral("guided_mindfulness_meditation"));
    QCOMPARE(page.items[1].title, QStringLiteral("Guided Mindfulness Meditation for Beginners"));
    QVERIFY(page.items[1].description.contains(QStringLiteral("15-minute guided meditation")));
    QCOMPARE(page.items[1].mediaType, QStringLiteral("audio"));
    QVERIFY(page.items[1].runtimeSec.has_value());
    QCOMPARE(*page.items[1].runtimeSec, 15 * 60 + 20);

    QCOMPARE(page.items[2].identifier, QStringLiteral("calming_visual_journey"));
    QCOMPARE(page.items[2].title, QStringLiteral("Calming Visual Journey Through Forest Streams"));
    QVERIFY(page.items[2].description.contains(QStringLiteral("flowing forest streams")));
    QCOMPARE(page.items[2].mediaType, QStringLiteral("movies"));
    QVERIFY(page.items[2].runtimeSec.has_value());
    QCOMPARE(*page.items[2].runtimeSec, 30 * 60);
}

void TestServicesAndStreaks::testArchiveResolvePlayableMediaFixtures() {
    // Video fixture: skips "private": "true", prefers h.264, percent-encodes spaces in /download/{id}/{encoded_file}
    {
        const QByteArray videoBytes = loadFixtureBytes(QStringLiteral("ia_metadata_video.json"));
        QVERIFY2(!videoBytes.isEmpty(), "Failed to load tests/fixtures/ia_metadata_video.json");

        ArchiveResolvedMedia resolved;
        QString err;
        QVERIFY2(ArchiveService::resolvePlayableMediaFromMetadata(
                     QStringLiteral("calming_visual_journey"),
                     QStringLiteral("movies"),
                     videoBytes,
                     resolved,
                     &err),
                 qPrintable(err));

        QCOMPARE(resolved.identifier, QStringLiteral("calming_visual_journey"));
        QCOMPARE(resolved.format, QStringLiteral("h.264"));
        QCOMPARE(resolved.fileName, QStringLiteral("calming_forest stream 1080p.h.264"));
        const QString encodedUrl = resolved.downloadUrl.toString(QUrl::FullyEncoded);
        QVERIFY2(encodedUrl.contains(QStringLiteral("/download/calming_visual_journey/calming_forest%20stream%201080p.h.264")),
                 qPrintable(encodedUrl));
        QVERIFY(!encodedUrl.contains(QStringLiteral("private_confidential_notes")));
    }

    // Audio fixture: skips "private": true, prefers VBR MP3
    {
        const QByteArray audioBytes = loadFixtureBytes(QStringLiteral("ia_metadata_audio.json"));
        QVERIFY2(!audioBytes.isEmpty(), "Failed to load tests/fixtures/ia_metadata_audio.json");

        ArchiveResolvedMedia resolved;
        QString err;
        QVERIFY2(ArchiveService::resolvePlayableMediaFromMetadata(
                     QStringLiteral("relaxation_nature_sounds"),
                     QStringLiteral("audio"),
                     audioBytes,
                     resolved,
                     &err),
                 qPrintable(err));

        QCOMPARE(resolved.identifier, QStringLiteral("relaxation_nature_sounds"));
        QCOMPARE(resolved.format, QStringLiteral("VBR MP3"));
        QCOMPARE(resolved.fileName, QStringLiteral("nature_sounds_vbr.mp3"));
        const QString encodedUrl = resolved.downloadUrl.toString(QUrl::FullyEncoded);
        QVERIFY2(encodedUrl.contains(QStringLiteral("/download/relaxation_nature_sounds/nature_sounds_vbr.mp3")),
                 qPrintable(encodedUrl));
        QVERIFY(!encodedUrl.contains(QStringLiteral("private_user_audit_log")));
    }

    // Metadata containing real archive.org formats (128Kbps MP3 / 512Kb MPEG4) must resolve cleanly
    {
        const QByteArray realWorldAudio = QByteArrayLiteral(R"({
            "files": [
                {"name": "chapter01.mp3", "format": "128Kbps MP3"},
                {"name": "chapter01_64kb.mp3", "format": "64Kbps MP3"}
            ]
        })");
        ArchiveResolvedMedia resolved;
        QString err;
        QVERIFY2(ArchiveService::resolvePlayableMediaFromMetadata(
                     QStringLiteral("calm_audiobook"), QStringLiteral("audio"), realWorldAudio, resolved, &err),
                 qPrintable(err));
        QCOMPARE(resolved.format, QStringLiteral("128Kbps MP3"));
        QVERIFY(resolved.downloadUrl.toString().endsWith(QStringLiteral("/download/calm_audiobook/chapter01.mp3")));

        const QUrl audioOnlyUrl = ArchiveService::buildSearchUrl(QStringLiteral("rain"), 1, 24, QStringLiteral("audio"));
        QVERIFY(audioOnlyUrl.query(QUrl::FullyDecoded).contains(QStringLiteral("mediatype:audio")));
        const QUrl videoOnlyUrl = ArchiveService::buildSearchUrl(QStringLiteral("yoga"), 1, 24, QStringLiteral("movies"));
        QVERIFY(videoOnlyUrl.query(QUrl::FullyDecoded).contains(QStringLiteral("mediatype:movies")));
        const QUrl textOnlyUrl = ArchiveService::buildSearchUrl(QStringLiteral("stoic quotes"), 1, 24, QStringLiteral("texts"));
        QVERIFY(textOnlyUrl.query(QUrl::FullyDecoded).contains(QStringLiteral("mediatype:texts")));
        const QUrl allMediaUrl = ArchiveService::buildSearchUrl(QStringLiteral("calm"), 1, 24);
        QVERIFY(allMediaUrl.query(QUrl::FullyDecoded).contains(QStringLiteral("mediatype:(texts OR audio OR movies)")));

        QVERIFY(!ArchiveService::queryForMood(QStringLiteral("anxious")).isEmpty());
        QVERIFY(!ArchiveService::queryForMood(QStringLiteral("sad")).isEmpty());
        QVERIFY(!ArchiveService::queryForMood(QStringLiteral("happy")).isEmpty());
        QVERIFY(!ArchiveService::queryForMood(QString()).isEmpty());
    }

    // Readable text/book metadata resolution: picks public .txt / DjVuTXT and ignores private files
    {
        const QByteArray bookMeta = QByteArrayLiteral(R"({
            "files": [
                {"name": "private_notes.txt", "format": "Text", "private": "true"},
                {"name": "meditations_djvu.txt", "format": "DjVuTXT"},
                {"name": "meditations.pdf", "format": "Text PDF"}
            ]
        })");
        ArchiveResolvedMedia textFile;
        QString err;
        QVERIFY2(ArchiveService::resolveReadableTextFromMetadata(
                     QStringLiteral("meditations_aurelius"), bookMeta, textFile, &err),
                 qPrintable(err));
        QCOMPARE(textFile.fileName, QStringLiteral("meditations_djvu.txt"));
        QVERIFY(textFile.downloadUrl.toString().endsWith(QStringLiteral("/download/meditations_aurelius/meditations_djvu.txt")));

        const QByteArray privateBookMeta = QByteArrayLiteral(R"({
            "files": [
                {"name": "secret.txt", "format": "Text", "private": true}
            ]
        })");
        QVERIFY(!ArchiveService::resolveReadableTextFromMetadata(
            QStringLiteral("private_book"), privateBookMeta, textFile, &err));
    }

    // Metadata containing ONLY private files must be rejected
    {
        const QByteArray onlyPrivate = QByteArrayLiteral(R"({
            "files": [
                {"name": "secret.mp3", "format": "VBR MP3", "private": "true"},
                {"name": "secret2.h264", "format": "h.264", "private": true}
            ]
        })");
        ArchiveResolvedMedia resolved;
        QString err;
        QVERIFY(!ArchiveService::resolvePlayableMediaFromMetadata(
            QStringLiteral("private_item"), QStringLiteral("audio"), onlyPrivate, resolved, &err));
    }
}

void TestServicesAndStreaks::testContentRepositoryAllMediaTypesAndBatch() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    VaultService vault(dir.path());
    auto pass = makeSecret("FreshSchemaPass#2026!");
    const VaultResult createRes = vault.createVault(pass, QString(), KeyDerivation::createMinimumTestParams());
    QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));

    ContentRepository contentRepo(vault.database());

    CachedContentItem book;
    book.identifier = QStringLiteral("meditations_aurelius");
    book.title = QStringLiteral("Meditations");
    book.mediaType = QStringLiteral("texts");
    book.category = QStringLiteral("Mindfulness");
    book.isFavorite = true;

    CachedContentItem audio;
    audio.identifier = QStringLiteral("calming_piano_01");
    audio.title = QStringLiteral("Calming Piano");
    audio.mediaType = QStringLiteral("audio");

    CachedContentItem video;
    video.identifier = QStringLiteral("forest_walk_01");
    video.title = QStringLiteral("Forest Walk");
    video.mediaType = QStringLiteral("movies");

    CachedContentItem weird;
    weird.identifier = QStringLiteral("live_concert_etree");
    weird.title = QStringLiteral("Live Ambient Set");
    weird.mediaType = QStringLiteral("etree"); // Must normalize cleanly without throwing

    QVERIFY(contentRepo.upsertCachedBatch({book, audio, video, weird}));

    const auto all = contentRepo.fetchAllCached(false);
    QCOMPARE(all.size(), 4);
    const auto favs = contentRepo.fetchAllCached(true);
    QCOMPARE(favs.size(), 1);
    QCOMPARE(favs.first().identifier, QStringLiteral("meditations_aurelius"));
    QCOMPARE(favs.first().mediaType, QStringLiteral("texts"));

    const auto normalized = contentRepo.findCached(QStringLiteral("live_concert_etree"));
    QVERIFY(normalized.has_value());
    QCOMPARE(normalized->mediaType, QStringLiteral("audio"));

    contentRepo.recordView(QStringLiteral("ia"), QStringLiteral("meditations_aurelius"));
    QVERIFY(contentRepo.recentlyViewedRefs(QStringLiteral("ia"), 7).contains(QStringLiteral("meditations_aurelius")));
}

void TestServicesAndStreaks::testEmbeddedSvgIconsRenderNonEmptyPixels() {
    const QStringList sampleIcons = {
        QStringLiteral(":/icons/moods/happy.svg"),
        QStringLiteral(":/icons/moods/anxious.svg"),
        QStringLiteral(":/icons/ui/breathing.svg"),
        QStringLiteral(":/icons/ui/trophy.svg"),
        QStringLiteral(":/icons/ui/star_filled.svg"),
        QStringLiteral(":/icons/companion.svg"),
        QStringLiteral(":/icons/tor.svg"),
        QStringLiteral(":/icons/home.svg")
    };
    for (const QString& path : sampleIcons) {
        QVERIFY2(QFile::exists(path), qPrintable(QStringLiteral("Missing resource: %1").arg(path)));
        const QIcon icon(path);
        const QImage img = icon.pixmap(32, 32).toImage().convertToFormat(QImage::Format_ARGB32);
        QCOMPARE(img.width(), 32);
        QCOMPARE(img.height(), 32);
        int nonTransparent = 0;
        for (int y = 0; y < img.height(); ++y) {
            const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                if (qAlpha(row[x]) > 0) {
                    ++nonTransparent;
                }
            }
        }
        QVERIFY2(nonTransparent > 40,
                 qPrintable(QStringLiteral("SVG icon rendered blank (missing qsvgicon plugin?): %1").arg(path)));
    }
}

void TestServicesAndStreaks::testLightDarkSwitchPreservesCardTextContrastAndAshWhiteIcons() {
    ThemeService theme;
    VaultUiPrefs lightPrefs;
    lightPrefs.theme = QStringLiteral("light");
    VaultUiPrefs darkPrefs;
    darkPrefs.theme = QStringLiteral("dark");

    QFrame card;
    card.setProperty("card", true);
    auto* titleLbl = new QLabel(QStringLiteral("Daily Affirmation"), &card);
    titleLbl->setProperty("role", QStringLiteral("cardTitle"));
    auto* affLbl = new QLabel(QStringLiteral("Steady and calm"), &card);
    affLbl->setProperty("role", QStringLiteral("affirmationText"));

    // 1) Start in Light -> switch to Dark -> verify bright text on dark card
    theme.applyUiPrefs(lightPrefs);
    theme.applyUiPrefs(darkPrefs);
    const QColor darkCardBg = card.palette().color(QPalette::Window);
    const QColor darkTitleFg = titleLbl->palette().color(QPalette::WindowText);
    const QColor darkAffFg = affLbl->palette().color(QPalette::WindowText);
    QVERIFY2(darkCardBg.lightness() < 60, qPrintable(darkCardBg.name()));
    QVERIFY2(darkTitleFg.lightness() > 200, qPrintable(darkTitleFg.name()));
    QVERIFY2(darkAffFg.lightness() > 200, qPrintable(darkAffFg.name()));

    // 2) Switch back to Light -> verify dark text on light card (no stale dark palette!)
    theme.applyUiPrefs(lightPrefs);
    const QColor lightCardBg = card.palette().color(QPalette::Window);
    const QColor lightTitleFg = titleLbl->palette().color(QPalette::WindowText);
    const QColor lightAffFg = affLbl->palette().color(QPalette::WindowText);
    QVERIFY2(lightCardBg.lightness() > 230, qPrintable(lightCardBg.name()));
    QVERIFY2(lightTitleFg.lightness() < 60, qPrintable(lightTitleFg.name()));
    QVERIFY2(lightAffFg.lightness() < 60, qPrintable(lightAffFg.name()));

    // 3) Verify Dark Mode SVG icons render in crisp ash white (#D8D8D8) and Light Mode in dark charcoal (#2B2B2B)
    for (const QString& path : {QStringLiteral(":/icons/home.svg"),
                                QStringLiteral(":/icons/companion.svg"),
                                QStringLiteral(":/icons/tor.svg"),
                                QStringLiteral(":/icons/ui/breathing.svg")}) {
        const QImage darkImg = ThemeService::themedPixmap(path, 24, true).toImage().convertToFormat(QImage::Format_ARGB32);
        const QImage lightImg = ThemeService::themedPixmap(path, 24, false).toImage().convertToFormat(QImage::Format_ARGB32);
        int darkBrightPx = 0;
        int lightDarkPx = 0;
        for (int y = 0; y < darkImg.height(); ++y) {
            const QRgb* dr = reinterpret_cast<const QRgb*>(darkImg.constScanLine(y));
            const QRgb* lr = reinterpret_cast<const QRgb*>(lightImg.constScanLine(y));
            for (int x = 0; x < darkImg.width(); ++x) {
                if (qAlpha(dr[x]) > 180 && qRed(dr[x]) >= 200 && qGreen(dr[x]) >= 200 && qBlue(dr[x]) >= 200) {
                    ++darkBrightPx;
                }
                if (qAlpha(lr[x]) > 180 && qRed(lr[x]) <= 70 && qGreen(lr[x]) <= 70 && qBlue(lr[x]) <= 70) {
                    ++lightDarkPx;
                }
            }
        }
        QVERIFY2(darkBrightPx > 20, qPrintable(QStringLiteral("Dark SVG not ash-white: %1").arg(path)));
        QVERIFY2(lightDarkPx > 20, qPrintable(QStringLiteral("Light SVG not dark charcoal: %1").arg(path)));
    }
}

QTEST_MAIN(TestServicesAndStreaks)
#include "tst_services_and_streaks.moc"
