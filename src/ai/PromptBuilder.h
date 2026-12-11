// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace moodboost {

class PromptBuilder {
public:
    struct ChatTurn {
        QString role; // "system", "user", "assistant"
        QString content;
    };

    /// Builds system prompt following §4.12 safety & persona rules.
    /// Prepends `/no_think` when `useNoThink` is true (SmolLM3), includes optional latest mood label (never journal notes),
    /// and injects crisis-care instruction when `crisisMode` is true.
    static QString buildCompanionSystemPrompt(bool useNoThink,
                                              const QString& latestMoodLabel = QString(),
                                              bool crisisMode = false);

    /// Formats messages using ChatML (`<|im_start|>role\ncontent<|im_end|>\n`) ending with `<|im_start|>assistant\n`.
    static QString formatChatML(const QVector<ChatTurn>& turns, bool addGenerationPrompt = true);

    /// Formats prompt for Llama.cpp and trims oldest user/assistant turns so estimated token count fits `maxContextTokens`
    /// while ALWAYS preserving the system & safety prompt (§4.12).
    static QString buildTrimmedCompanionPrompt(const QString& systemPrompt,
                                               const QVector<AIMessage>& history,
                                               const QString& latestUserMessage,
                                               int maxContextTokens = 4096,
                                               int reservedNewTokens = 400);

    static QString buildAffirmationPrompt(bool useNoThink, const QString& moodLabel);
    static QString buildReflectionPrompt(bool useNoThink, const QString& entryText, const QString& contextKind);
    static QString buildSearchSuggestionsPrompt(bool useNoThink, const QString& moodCategory);

    /// Strips `<think>...</think>` blocks (including trailing unclosed `<think>...` during streaming, §4.12).
    static QString stripThinkBlocks(const QString& rawText);

    /// GBNF grammar constraining output to a JSON array of 1 to 3 short search query strings (§4.12, §7).
    static QByteArray searchSuggestionsGbnfGrammar();

    /// Parses and validates a GBNF-constrained JSON array of 1..3 search strings.
    static bool parseSearchSuggestionsJson(const QString& jsonText, QStringList& outSuggestions);

    /// Reads `tokenizer.chat_template` directly from a GGUF v2/v3 file or buffer for template verification tests (§4.12, §7).
    static QString extractChatTemplateFromGgufBytes(const QByteArray& ggufHeaderBytes);
};

} // namespace moodboost
