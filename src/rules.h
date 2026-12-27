#pragma once

#include <string>
#include <string_view>
#include <vector>

enum class RuleAction {
    Keep,
    Convert,
};

enum class RuleMatch {
    Exact,
    Prefix,
    Contains,
};

struct Rule {
    std::string pattern;
    RuleMatch match = RuleMatch::Exact;
    bool case_sensitive = false;
    RuleAction action = RuleAction::Keep;
    int priority = 0;
    bool after_hyphen = false;
};

enum class RuleDecision {
    NoOpinion,
    Keep,
    Convert,
};

class RuleEngine {
public:
    static void set_rules(const std::vector<Rule>& rules);
    static void clear() noexcept;

    [[nodiscard]] static RuleDecision evaluate(std::wstring_view typed, std::wstring_view converted);

    // Human-readable editor format:
    // <priority> <keep|convert> <exact|prefix|contains> <ci|cs> <token|parts> <pattern>
    [[nodiscard]] static bool parse_text(
        std::wstring_view text,
        std::vector<Rule>& out,
        std::wstring& error);
    [[nodiscard]] static std::wstring format_text(const std::vector<Rule>& rules);
};
