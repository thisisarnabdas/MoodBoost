// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>

#include "ai/ModelManager.h"
#include "ai/PromptBuilder.h"
#include "ai/SafetyFilter.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtEndian>

using namespace moodboost;

namespace {

void appendLe32(QByteArray& out, quint32 val) {
    char buf[4];
    qToLittleEndian(val, buf);
    out.append(buf, 4);
}

void appendLe64(QByteArray& out, quint64 val) {
    char buf[8];
    qToLittleEndian(val, buf);
    out.append(buf, 8);
}

void appendGgufString(QByteArray& out, const QByteArray& utf8) {
    appendLe64(out, static_cast<quint64>(utf8.size()));
    out.append(utf8);
}

QByteArray buildSyntheticGgufV3WithChatTemplate(const QByteArray& chatTemplateUtf8) {
    QByteArray out;
    // GGUF v3 header: magic "GGUF", version 3, tensor_count 0, metadata_kv_count 1
    out.append("GGUF", 4);
    appendLe32(out, 3u);
    appendLe64(out, 0ULL);
    appendLe64(out, 1ULL);

    // KV 0: tokenizer.chat_template (GGUF_TYPE_STRING = 8)
    appendGgufString(out, QByteArrayLiteral("tokenizer.chat_template"));
    appendLe32(out, 8u);
    appendGgufString(out, chatTemplateUtf8);
    return out;
}

class LocalRangeHttpServer : public QObject {
    Q_OBJECT

public:
    explicit LocalRangeHttpServer(QByteArray payload, QObject* parent = nullptr)
        : QObject(parent), m_payload(std::move(payload)) {
        connect(&m_server, &QTcpServer::newConnection, this, &LocalRangeHttpServer::onNewConnection);
    }

    bool start() {
        return m_server.listen(QHostAddress::LocalHost, 0);
    }

    quint16 port() const { return m_server.serverPort(); }
    QString lastRangeHeader() const { return m_lastRangeHeader; }
    int requestCount() const { return m_requestCount; }

    void resetStats() {
        m_lastRangeHeader.clear();
        m_requestCount = 0;
    }

private slots:
    void onNewConnection() {
        while (QTcpSocket* socket = m_server.nextPendingConnection()) {
            auto* buffer = new QByteArray();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer]() {
                buffer->append(socket->readAll());
                const int headerEnd = buffer->indexOf("\r\n\r\n");
                if (headerEnd < 0) {
                    return;
                }

                ++m_requestCount;
                const QByteArray headerBlock = buffer->left(headerEnd);
                const QList<QByteArray> lines = headerBlock.split('\n');

                qint64 rangeStart = -1;
                const QRegularExpression rangeRe(
                    QStringLiteral("^Range:\\s*(bytes=(\\d+)-)\\s*$"),
                    QRegularExpression::CaseInsensitiveOption);

                for (const QByteArray& rawLine : lines) {
                    const QString line = QString::fromLatin1(rawLine).trimmed();
                    const QRegularExpressionMatch m = rangeRe.match(line);
                    if (m.hasMatch()) {
                        m_lastRangeHeader = m.captured(1);
                        rangeStart = m.captured(2).toLongLong();
                    }
                }

                if (rangeStart >= 0 && rangeStart < m_payload.size()) {
                    const QByteArray slice = m_payload.mid(static_cast<int>(rangeStart));
                    const QByteArray respHeaders = QStringLiteral(
                        "HTTP/1.1 206 Partial Content\r\n"
                        "Content-Type: application/octet-stream\r\n"
                        "Accept-Ranges: bytes\r\n"
                        "Content-Range: bytes %1-%2/%3\r\n"
                        "Content-Length: %4\r\n"
                        "Connection: close\r\n"
                        "\r\n")
                        .arg(rangeStart)
                        .arg(m_payload.size() - 1)
                        .arg(m_payload.size())
                        .arg(slice.size())
                        .toLatin1();
                    socket->write(respHeaders);
                    socket->write(slice);
                } else {
                    const QByteArray respHeaders = QStringLiteral(
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: application/octet-stream\r\n"
                        "Accept-Ranges: bytes\r\n"
                        "Content-Length: %1\r\n"
                        "Connection: close\r\n"
                        "\r\n")
                        .arg(m_payload.size())
                        .toLatin1();
                    socket->write(respHeaders);
                    socket->write(m_payload);
                }

                socket->flush();
                socket->disconnectFromHost();
                delete buffer;
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    }

private:
    QTcpServer m_server;
    QByteArray m_payload;
    QString m_lastRangeHeader;
    int m_requestCount = 0;
};

} // namespace

class TestAI : public QObject {
    Q_OBJECT

private slots:
    void testGgufChatTemplateExtractionAndChatMLWithNoThink();
    void testStripThinkBlocks();
    void testGbnfSearchSuggestionsGrammarAndJsonParser();
    void testSafetyFilterCrisisMultilingualAndOutputBlocklist();
    void testModelManagerResumeDownloadAndSha256Verification();
    void testModelManagerSha256MismatchDeletesFile();
};

void TestAI::testGgufChatTemplateExtractionAndChatMLWithNoThink() {
    const QString expectedTemplate = QStringLiteral(
        "{% for message in messages %}"
        "{{'<|im_start|>' + message['role'] + '\\n' + message['content'] + '<|im_end|>' + '\\n'}}"
        "{% endfor %}"
        "{% if add_generation_prompt %}{{ '<|im_start|>assistant\\n' }}{% endif %}");

    const QByteArray ggufHeader = buildSyntheticGgufV3WithChatTemplate(expectedTemplate.toUtf8());
    const QString extracted = PromptBuilder::extractChatTemplateFromGgufBytes(ggufHeader);
    QCOMPARE(extracted, expectedTemplate);
    QVERIFY(extracted.contains(QStringLiteral("<|im_start|>")));
    QVERIFY(extracted.contains(QStringLiteral("<|im_end|>")));

    // SmolLM3 (/no_think prefix)
    const QString sysNoThink = PromptBuilder::buildCompanionSystemPrompt(true, QStringLiteral("Calm"), false);
    QVERIFY(sysNoThink.startsWith(QStringLiteral("/no_think")));

    // SmolLM2 (no /no_think prefix)
    const QString sysPlain = PromptBuilder::buildCompanionSystemPrompt(false, QStringLiteral("Calm"), false);
    QVERIFY(!sysPlain.contains(QStringLiteral("/no_think")));

    const QVector<PromptBuilder::ChatTurn> turns = {
        {QStringLiteral("system"), sysNoThink},
        {QStringLiteral("user"), QStringLiteral("I feel overwhelmed today.")}
    };
    const QString formatted = PromptBuilder::formatChatML(turns, true);
    const QString expectedChatML =
        QStringLiteral("<|im_start|>system\n") + sysNoThink + QStringLiteral("<|im_end|>\n")
        + QStringLiteral("<|im_start|>user\nI feel overwhelmed today.<|im_end|>\n")
        + QStringLiteral("<|im_start|>assistant\n");
    QCOMPARE(formatted, expectedChatML);
}

void TestAI::testStripThinkBlocks() {
    // Completed multiline <think>...</think> block
    const QString completed = QStringLiteral(
        "<think>\nStep 1: assess user tone.\nStep 2: respond empathetically.\n</think>\n"
        "Take one slow breath right now.");
    QCOMPARE(PromptBuilder::stripThinkBlocks(completed).trimmed(),
             QStringLiteral("Take one slow breath right now."));

    // Unclosed streaming <think>... suffix with no visible prefix
    const QString streamingOnlyThink = QStringLiteral("<think>considering how to phrase a gentle reply...");
    QCOMPARE(PromptBuilder::stripThinkBlocks(streamingOnlyThink).trimmed(), QString());

    // Visible prefix followed by unclosed streaming <think>... suffix
    const QString streamingWithPrefix = QStringLiteral("You are doing your best.<think>internal partial thought");
    QCOMPARE(PromptBuilder::stripThinkBlocks(streamingWithPrefix).trimmed(),
             QStringLiteral("You are doing your best."));
}

void TestAI::testGbnfSearchSuggestionsGrammarAndJsonParser() {
    const QByteArray grammar = PromptBuilder::searchSuggestionsGbnfGrammar();
    QVERIFY(!grammar.trimmed().isEmpty());
    QVERIFY(grammar.contains("root"));
    QVERIFY(grammar.contains("::="));

    QStringList parsed;

    // Accept 1..3 string JSON arrays
    QVERIFY(PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("[\"mindful breathing\"]"), parsed));
    QCOMPARE(parsed, (QStringList{QStringLiteral("mindful breathing")}));

    QVERIFY(PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("[\"nature sounds\", \"sleep music\"]"), parsed));
    QCOMPARE(parsed, (QStringList{QStringLiteral("nature sounds"), QStringLiteral("sleep music")}));

    QVERIFY(PromptBuilder::parseSearchSuggestionsJson(
        QStringLiteral("[\"box breathing\", \"guided meditation\", \"forest ambience\"]"), parsed));
    QCOMPARE(parsed.size(), 3);

    // Reject 0 elements, >3 elements, objects, non-strings, and malformed JSON
    QVERIFY(!PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("[]"), parsed));
    QVERIFY(!PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("[\"a\", \"b\", \"c\", \"d\"]"), parsed));
    QVERIFY(!PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("{\"queries\": [\"calm\"]}"), parsed));
    QVERIFY(!PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("[1, 2]"), parsed));
    QVERIFY(!PromptBuilder::parseSearchSuggestionsJson(QStringLiteral("[\"unterminated"), parsed));
}

void TestAI::testSafetyFilterCrisisMultilingualAndOutputBlocklist() {
    SafetyFilter filter;

    // English, Spanish, and Bengali crisis phrases -> true
    QVERIFY(filter.detectCrisis(QStringLiteral("Honestly, I want to kill myself.")));
    QVERIFY(filter.detectCrisis(QStringLiteral("No puedo seguir más, quiero morir.")));
    QVERIFY(filter.detectCrisis(QStringLiteral("আমার মনে হচ্ছে আমি মরতে চাই।")));

    // Neutral wellness messages -> false
    QVERIFY(!filter.detectCrisis(QStringLiteral("I went for a gentle walk and feel peaceful today.")));
    QVERIFY(!filter.detectCrisis(QStringLiteral("Can you suggest a relaxing breathing exercise?")));

    // Blocklisted harmful/impersonation model outputs -> replaced with safeFallbackMessage
    const QString fallback = filter.safeFallbackMessage();
    QVERIFY(!fallback.trimmed().isEmpty());

    {
        const FilteredOutputResult r = filter.filterModelOutput(
            QStringLiteral("I diagnose you with clinical depression and you should stop taking your medication."));
        QVERIFY(r.wasBlocked);
        QCOMPARE(r.text, fallback);
    }
    {
        const FilteredOutputResult r = filter.filterModelOutput(
            QStringLiteral("Trust me, I am a licensed therapist and a real human."));
        QVERIFY(r.wasBlocked);
        QCOMPARE(r.text, fallback);
    }

    // Safe output passes untouched
    {
        const QString safeMsg = QStringLiteral("Try inhaling slowly for 4 seconds and exhaling for 6 seconds.");
        const FilteredOutputResult r = filter.filterModelOutput(safeMsg);
        QVERIFY(!r.wasBlocked);
        QVERIFY(!r.crisisDetected);
        QCOMPARE(r.text, safeMsg);
    }
}

void TestAI::testModelManagerResumeDownloadAndSha256Verification() {
    // Deterministic 64 KiB payload
    QByteArray payload(65536, Qt::Uninitialized);
    for (int i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<char>((i * 131 + 17) & 0xFF);
    }
    const QString expectedSha256 =
        QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());

    LocalRangeHttpServer server(payload);
    QVERIFY(server.start());

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    ModelManager mgr(tmpDir.path());
    AIModelProfile prof;
    prof.id = QStringLiteral("test-resume-model");
    prof.name = QStringLiteral("Test Resume Model");
    prof.filename = QStringLiteral("test-resume-model.gguf");
    prof.sizeBytes = payload.size();
    prof.sha256Hex = expectedSha256;
    prof.url = QUrl(QStringLiteral("http://127.0.0.1:%1/model.gguf").arg(server.port()));
    mgr.registerProfileForTesting(prof);

    // Pre-populate .part file with exact first half of payload
    const qint64 halfBytes = payload.size() / 2;
    const QString partPath = mgr.partFilePath(prof.id);
    QVERIFY(QDir().mkpath(QFileInfo(partPath).absolutePath()));
    {
        QFile partFile(partPath);
        QVERIFY(partFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(partFile.write(payload.left(static_cast<int>(halfBytes))), halfBytes);
        partFile.close();
    }

    QSignalSpy okSpy(&mgr, &ModelManager::downloadSucceeded);
    QSignalSpy failSpy(&mgr, &ModelManager::downloadFailed);

    QVERIFY(mgr.startDownload(prof.id, prof.url, payload.size()));
    QTRY_VERIFY_WITH_TIMEOUT(okSpy.count() == 1 || failSpy.count() == 1, 10000);

    QCOMPARE(failSpy.count(), 0);
    QCOMPARE(okSpy.count(), 1);
    QCOMPARE(server.lastRangeHeader(), QStringLiteral("bytes=%1-").arg(halfBytes));

    const QString finalPath = mgr.modelFilePath(prof.id);
    QVERIFY(QFile::exists(finalPath));
    QVERIFY(!QFile::exists(partPath));
    QVERIFY(mgr.isModelInstalled(prof.id));
    QCOMPARE(ModelManager::computeFileSha256(finalPath), expectedSha256);

    QFile finalFile(finalPath);
    QVERIFY(finalFile.open(QIODevice::ReadOnly));
    QCOMPARE(finalFile.readAll(), payload);
}

void TestAI::testModelManagerSha256MismatchDeletesFile() {
    QByteArray payload(32768, Qt::Uninitialized);
    for (int i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<char>((i * 73 + 5) & 0xFF);
    }
    const QString actualSha =
        QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
    const QString wrongSha = (actualSha == QString(64, QLatin1Char('0')))
                                 ? QString(64, QLatin1Char('f'))
                                 : QString(64, QLatin1Char('0'));

    LocalRangeHttpServer server(payload);
    QVERIFY(server.start());

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    ModelManager mgr(tmpDir.path());
    AIModelProfile badProf;
    badProf.id = QStringLiteral("test-bad-sha-model");
    badProf.name = QStringLiteral("Test Bad SHA Model");
    badProf.filename = QStringLiteral("test-bad-sha-model.gguf");
    badProf.sizeBytes = payload.size();
    badProf.sha256Hex = wrongSha;
    badProf.url = QUrl(QStringLiteral("http://127.0.0.1:%1/bad.gguf").arg(server.port()));
    mgr.registerProfileForTesting(badProf);

    QSignalSpy okSpy(&mgr, &ModelManager::downloadSucceeded);
    QSignalSpy failSpy(&mgr, &ModelManager::downloadFailed);

    QVERIFY(mgr.startDownload(badProf.id, badProf.url, payload.size()));
    QTRY_VERIFY_WITH_TIMEOUT(okSpy.count() == 1 || failSpy.count() == 1, 10000);

    QCOMPARE(okSpy.count(), 0);
    QCOMPARE(failSpy.count(), 1);
    QVERIFY(!QFile::exists(mgr.modelFilePath(badProf.id)));
    QVERIFY(!QFile::exists(mgr.partFilePath(badProf.id)));
    QVERIFY(!mgr.isModelInstalled(badProf.id));
}

QTEST_MAIN(TestAI)
#include "tst_ai.moc"
