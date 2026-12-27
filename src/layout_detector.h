#pragma once

#include "translator.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

class LayoutDetector {
public:
    static constexpr std::size_t min_word_length = 3;

    enum class CaseCorrection {
        None,
        TwoUpperLetters,
        InvertedCase,
    };

    struct BehaviorOptions {
        bool fix_two_upper_letters = true;
        bool fix_inverted_case = true;
        bool dont_convert_capitals = true;
        bool ignore_password_like_tokens = true;
    };

    struct WordDecision {
        bool switch_layout = false;
        CaseCorrection correction = CaseCorrection::None;
        bool rewrite_case = false;
        std::wstring output;
    };

    static void load_bundled_dictionaries();
    static void set_user_words(const std::vector<std::string>& extra_en, const std::vector<std::string>& extra_ru);
    static void set_exceptions(const std::vector<std::string>& words);
    static void set_behavior_options(const BehaviorOptions& options) noexcept;
    [[nodiscard]] static BehaviorOptions behavior_options() noexcept;

    [[nodiscard]] static bool is_technical_token(std::wstring_view text) noexcept;
    [[nodiscard]] static bool is_exception_word(std::wstring_view text, Translator::Layout layout);
    // True when text is a valid in-progress word (dictionary prefix) in its own
    // language; used to avoid an over-eager early conversion.
    [[nodiscard]] static bool is_word_prefix(std::wstring_view text, Translator::Layout layout);
    [[nodiscard]] static bool looks_like_secret_token(std::wstring_view text) noexcept;

    [[nodiscard]] static WordDecision decide(
        std::wstring_view typed,
        std::wstring_view converted,
        Translator::Layout source,
        std::size_t min_length = min_word_length,
        bool auto_actions = true,
        bool caps_lock_active = false,
        bool early = false);

    [[nodiscard]] static bool should_switch(
        std::wstring_view typed,
        std::wstring_view converted,
        Translator::Layout source,
        std::size_t min_length = min_word_length);

    // Stricter variant for early (by-prefix) conversion: fires on a curated
    // trigger prefix, a known word or a rule, never on an ordinary dictionary prefix.
    [[nodiscard]] static bool should_switch_early(
        std::wstring_view typed,
        std::wstring_view converted,
        Translator::Layout source,
        std::size_t min_length = min_word_length);
};
