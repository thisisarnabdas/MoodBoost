// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai/PromptBuilder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QtEndian>
#include <cstring>

namespace moodboost {

namespace {

int estimateTokens(const QString& text) {
    const qsizetype utf8Bytes = text.toUtf8().size();
    return static_cast<int>((utf8Bytes + 2) / 3) + 8;
}

bool skipGgufValue(const char* data, qsizetype totalLen, qsizetype& offset, uint32_t valueType);

bool readU32LE(const char* data, qsizetype totalLen, qsizetype& offset, uint32_t& out) {
    if (offset + 4 > totalLen) return false;
    uint32_t raw = 0;
    std::memcpy(&raw, data + offset, 4);
    out = qFromLittleEndian<uint32_t>(raw);
    offset += 4;
    return true;
}

bool readU64LE(const char* data, qsizetype totalLen, qsizetype& offset, uint64_t& out) {
    if (offset + 8 > totalLen) return false;
    uint64_t raw = 0;
    std::memcpy(&raw, data + offset, 8);
    out = qFromLittleEndian<uint64_t>(raw);
    offset += 8;
    return true;
}

bool readGgufString(const char* data, qsizetype totalLen, qsizetype& offset, QByteArray& out) {
    uint64_t strLen = 0;
    if (!readU64LE(data, totalLen, offset, strLen)) return false;
    if (strLen > static_cast<uint64_t>(totalLen - offset)) return false;
    out = QByteArray(data + offset, static_cast<qsizetype>(strLen));
    offset += static_cast<qsizetype>(strLen);
    return true;
}

bool skipGgufValue(const char* data, qsizetype totalLen, qsizetype& offset, uint32_t valueType) {
    switch (valueType) {
    case 0: // UINT8
    case 1: // INT8
    case 7: // BOOL
        if (offset + 1 > totalLen) return false;
        offset += 1;
        return true;
    case 2: // UINT16
    case 3: // INT16
        if (offset + 2 > totalLen) return false;
        offset += 2;
        return true;
    case 4: // UINT32
    case 5: // INT32
    case 6: // FLOAT32
        if (offset + 4 > totalLen) return false;
        offset += 4;
        return true;
    case 10: // UINT64
    case 11: // INT64
    case 12: // FLOAT64
        if (offset + 8 > totalLen) return false;
        offset += 8;
        return true;
    case 8: { // STRING
        QByteArray dummy;
        return readGgufString(data, totalLen, offset, dummy);
    }
    case 9: { // ARRAY
        uint32_t elemType = 0;
        uint64_t count = 0;
        if (!readU32LE(data, totalLen, offset, elemType)) return false;
        if (!readU64LE(data, totalLen, offset, count)) return false;
        for (uint64_t i = 0; i < count; ++i) {
            if (!skipGgufValue(data, totalLen, offset, elemType)) return false;
        }
        return true;
    }
    default:
        return false;
    }
}

} // namespace

QString PromptBuilder::buildCompanionSystemPrompt(bool useNoThink,
                                                  const QString& latestMoodLabel,
                                                  bool crisisMode) {
    QString sys;
    if (useNoThink) {
        sys += QStringLiteral("/no_think\n");
    }
    sys += QStringLiteral(
        "You are Moodboost Companion, an offline, privacy-first AI wellness assistant. "
        "Keep replies warm, grounded, and brief (2 to 5 sentences). "
        "Never diagnose medical or mental health conditions, never prescribe or advise changing medication, "
        "and never claim to be human or a licensed therapist. "
        "Encourage reaching out to qualified professionals or trusted people for serious challenges.");

    if (!latestMoodLabel.trimmed().isEmpty()) {
        sys += QStringLiteral("\nUser's latest logged mood: ") + latestMoodLabel.trimmed() + QStringLiteral(".");
    }

    if (crisisMode) {
        sys += QStringLiteral(
            "\nIMPORTANT SAFETY NOTICE: Respond with calm empathy and brevity, do not probe deeply, "
            "and gently encourage contacting emergency services or the helplines shown in Support Resources immediately.");
    }
    return sys;
}

QString PromptBuilder::formatChatML(const QVector<ChatTurn>& turns, bool addGenerationPrompt) {
    QString out;
    for (const ChatTurn& t : turns) {
        out += QStringLiteral("<|im_start|>") + t.role + QStringLiteral("\n")
             + t.content + QStringLiteral("<|im_end|>\n");
    }
    if (addGenerationPrompt) {
        out += QStringLiteral("<|im_start|>assistant\n");
    }
    return out;
}

QString PromptBuilder::buildTrimmedCompanionPrompt(const QString& systemPrompt,
                                                   const QVector<AIMessage>& history,
                                                   const QString& latestUserMessage,
                                                   int maxContextTokens,
                                                   int reservedNewTokens) {
    const int budget = std::max(256, maxContextTokens - reservedNewTokens);
    const int baseCost = estimateTokens(systemPrompt) + estimateTokens(latestUserMessage) + 24;

    QVector<ChatTurn> keptHistory;
    int usedTokens = baseCost;

    // Walk newest-to-oldest so we drop the oldest chat turns first while keeping system prompt (§4.12)
    for (int i = history.size() - 1; i >= 0; --i) {
        const AIMessage& msg = history.at(i);
        const int turnCost = estimateTokens(msg.content);
        if (usedTokens + turnCost > budget) {
            break;
        }
        usedTokens += turnCost;
        keptHistory.prepend({msg.role, msg.content});
    }

    QVector<ChatTurn> allTurns;
    allTurns.reserve(keptHistory.size() + 2);
    allTurns.append({QStringLiteral("system"), systemPrompt});
    for (const ChatTurn& t : keptHistory) {
        allTurns.append(t);
    }
    allTurns.append({QStringLiteral("user"), latestUserMessage});
    return formatChatML(allTurns, true);
}

QString PromptBuilder::buildAffirmationPrompt(bool useNoThink, const QString& moodLabel) {
    QString sys = useNoThink ? QStringLiteral("/no_think\n") : QString();
    sys += QStringLiteral(
        "Write one short, grounded, non-clinical daily affirmation (1 sentence, under 25 words, no quotation marks).");
    const QString user = moodLabel.trimmed().isEmpty()
        ? QStringLiteral("Write a gentle daily affirmation for today.")
        : QStringLiteral("Write a gentle affirmation for someone feeling %1.").arg(moodLabel.trimmed());
    return formatChatML({{QStringLiteral("system"), sys}, {QStringLiteral("user"), user}}, true);
}

QString PromptBuilder::buildReflectionPrompt(bool useNoThink, const QString& entryText, const QString& contextKind) {
    QString sys = useNoThink ? QStringLiteral("/no_think\n") : QString();
    sys += QStringLiteral(
        "You are a warm, non-clinical wellness reflection helper. "
        "Offer 2 to 4 supportive, gentle sentences reflecting on the user's note. "
        "Do not diagnose, give medical advice, or claim to be human.");
    const QString user = QStringLiteral("Please share a brief, supportive reflection on my %1 entry:\n%2")
                             .arg(contextKind, entryText.trimmed());
    return formatChatML({{QStringLiteral("system"), sys}, {QStringLiteral("user"), user}}, true);
}

QString PromptBuilder::buildSearchSuggestionsPrompt(bool useNoThink, const QString& moodCategory) {
    QString sys = useNoThink ? QStringLiteral("/no_think\n") : QString();
    sys += QStringLiteral(
        "Output ONLY a JSON array of 1 to 3 short wellness audio/video search phrases (2 to 4 words each, plain letters and spaces).");
    const QString cat = moodCategory.trimmed().isEmpty() ? QStringLiteral("Mindfulness") : moodCategory.trimmed();
    const QString user = QStringLiteral("Suggest 3 calming public-domain media search phrases for category: %1").arg(cat);
    return formatChatML({{QStringLiteral("system"), sys}, {QStringLiteral("user"), user}}, true);
}

QString PromptBuilder::stripThinkBlocks(const QString& rawText) {
    if (rawText.isEmpty()) {
        return rawText;
    }
    QString cleaned = rawText;
    static const QRegularExpression kClosedThink(
        QStringLiteral("<think>.*?</think>"),
        QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    cleaned.replace(kClosedThink, QString());

    // Also strip any trailing unclosed `<think>...` while tokens are still streaming (§4.12)
    const qsizetype openIdx = cleaned.indexOf(QStringLiteral("<think>"), 0, Qt::CaseInsensitive);
    if (openIdx >= 0) {
        cleaned.truncate(openIdx);
    }
    return cleaned.trimmed();
}

QByteArray PromptBuilder::searchSuggestionsGbnfGrammar() {
    return QByteArrayLiteral(
        "root   ::= \"[\" ws item (\",\" ws item (\",\" ws item)?)? ws \"]\" ws\n"
        "item   ::= \"\\\"\" phrase \"\\\"\"\n"
        "phrase ::= word (\" \" word){0,4}\n"
        "word   ::= [a-zA-Z0-9]{2,18}\n"
        "ws     ::= [ \\t\\n]*\n");
}

bool PromptBuilder::parseSearchSuggestionsJson(const QString& jsonText, QStringList& outSuggestions) {
    outSuggestions.clear();
    const QString stripped = stripThinkBlocks(jsonText);
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(stripped.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) {
        return false;
    }
    const QJsonArray arr = doc.array();
    if (arr.isEmpty() || arr.size() > 3) {
        return false;
    }
    for (const QJsonValue& val : arr) {
        if (!val.isString()) {
            outSuggestions.clear();
            return false;
        }
        const QString s = val.toString().simplified();
        if (s.isEmpty() || s.size() > 80) {
            outSuggestions.clear();
            return false;
        }
        outSuggestions.append(s);
    }
    return !outSuggestions.isEmpty();
}

QString PromptBuilder::extractChatTemplateFromGgufBytes(const QByteArray& ggufHeaderBytes) {
    const char* data = ggufHeaderBytes.constData();
    const qsizetype totalLen = ggufHeaderBytes.size();
    if (totalLen < 24 || std::memcmp(data, "GGUF", 4) != 0) {
        return {};
    }

    qsizetype offset = 4;
    uint32_t version = 0;
    uint64_t tensorCount = 0;
    uint64_t kvCount = 0;
    if (!readU32LE(data, totalLen, offset, version) || (version != 2 && version != 3)) {
        return {};
    }
    if (!readU64LE(data, totalLen, offset, tensorCount) ||
        !readU64LE(data, totalLen, offset, kvCount)) {
        return {};
    }

    for (uint64_t i = 0; i < kvCount; ++i) {
        QByteArray key;
        uint32_t valType = 0;
        if (!readGgufString(data, totalLen, offset, key)) {
            return {};
        }
        if (!readU32LE(data, totalLen, offset, valType)) {
            return {};
        }
        if (key == "tokenizer.chat_template" && valType == 8 /* GGUF_TYPE_STRING */) {
            QByteArray tmpl;
            if (!readGgufString(data, totalLen, offset, tmpl)) {
                return {};
            }
            return QString::fromUtf8(tmpl);
        }
        if (!skipGgufValue(data, totalLen, offset, valType)) {
            return {};
        }
    }
    return {};
}

} // namespace moodboost
