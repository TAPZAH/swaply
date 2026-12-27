#include "rules.h"

#include "utf8.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>

namespace {

struct CompiledRule {
    std::wstring pattern;
    RuleMatch match = RuleMatch::Exact;
    bool case_sensitive = false;
    RuleAction action = RuleAction::Keep;
    int priority = 0;
    bool after_hyphen = false;
    std::size_t order = 0;
};

std::vector<CompiledRule> g_rules;

[[nodiscard]] wchar_t fold_char(wchar_t ch) noexcept {
    if (ch >= L'A' && ch <= L'Z') {
        return static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (ch >= L'А' && ch <= L'Я') {
        return static_cast<wchar_t>(ch - L'А' + L'а');
    }
    if (ch == L'Ё' || ch == L'ё') {
        return L'е';
    }
    return ch;
}

[[nodiscard]] std::wstring fold_text(std::wstring_view text) {
    std::wstring result;
    result.reserve(text.size());
    for (const wchar_t ch : text) {
        result.push_back(fold_char(ch));
    }
    return result;
}

[[nodiscard]] bool is_hyphen(wchar_t ch) noexcept {
    return ch == L'-' || ch == L'\u2013' || ch == L'\u2014';
}

[[nodiscard]] std::vector<std::wstring_view> split_parts(std::wstring_view text) {
    std::vector<std::wstring_view> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!is_hyphen(text[i])) {
            continue;
        }
        if (i > start) {
            parts.push_back(text.substr(start, i - start));
        }
        start = i + 1;
    }
    if (start < text.size()) {
        parts.push_back(text.substr(start));
    }
    return parts;
}

[[nodiscard]] bool starts_with_ci_ascii(std::wstring_view text, std::wstring_view prefix) noexcept {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        const wchar_t a = text[i];
        const wchar_t b = prefix[i];
        const wchar_t la = (a >= L'A' && a <= L'Z') ? static_cast<wchar_t>(a - L'A' + L'a') : a;
        const wchar_t lb = (b >= L'A' && b <= L'Z') ? static_cast<wchar_t>(b - L'A' + L'a') : b;
        if (la != lb) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool equals_ci_ascii(std::wstring_view a, std::wstring_view b) noexcept {
    return a.size() == b.size() && starts_with_ci_ascii(a, b);
}

[[nodiscard]] bool pattern_matches(
    const CompiledRule& rule,
    std::wstring_view candidate) {
    if (rule.pattern.empty() || candidate.empty()) {
        return false;
    }
    if (rule.case_sensitive) {
        switch (rule.match) {
        case RuleMatch::Exact:
            return candidate == rule.pattern;
        case RuleMatch::Prefix:
            return candidate.size() >= rule.pattern.size() &&
                   candidate.compare(0, rule.pattern.size(), rule.pattern) == 0;
        case RuleMatch::Contains:
            return candidate.find(rule.pattern) != std::wstring_view::npos;
        }
        return false;
    }

    const std::wstring folded_candidate = fold_text(candidate);
    const std::wstring folded_pattern = fold_text(rule.pattern);
    switch (rule.match) {
    case RuleMatch::Exact:
        return folded_candidate == folded_pattern;
    case RuleMatch::Prefix:
        return folded_candidate.size() >= folded_pattern.size() &&
               folded_candidate.compare(0, folded_pattern.size(), folded_pattern) == 0;
    case RuleMatch::Contains:
        return folded_candidate.find(folded_pattern) != std::wstring::npos;
    }
    return false;
}

[[nodiscard]] bool rule_matches(const CompiledRule& rule, std::wstring_view typed, std::wstring_view converted) {
    // "convert" describes what the user actually typed, so it must not also
    // fire on the already-converted text (that would switch the word back on
    // the next delimiter). "keep" protects a word in either direction.
    const bool check_converted = rule.action == RuleAction::Keep;
    if (pattern_matches(rule, typed) || (check_converted && pattern_matches(rule, converted))) {
        return true;
    }
    if (!rule.after_hyphen) {
        return false;
    }

    const auto typed_parts = split_parts(typed);
    const auto converted_parts = split_parts(converted);
    const std::size_t count = typed_parts.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (pattern_matches(rule, typed_parts[i])) {
            return true;
        }
        if (check_converted && i < converted_parts.size() && pattern_matches(rule, converted_parts[i])) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::wstring trim(std::wstring_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && (text[begin] == L' ' || text[begin] == L'\t' || text[begin] == L'\r')) {
        ++begin;
    }
    while (end > begin && (text[end - 1] == L' ' || text[end - 1] == L'\t' || text[end - 1] == L'\r')) {
        --end;
    }
    return std::wstring(text.substr(begin, end - begin));
}

[[nodiscard]] bool parse_priority_token(std::wstring_view token, int& out) {
    const std::string ascii = wide_to_utf8(token);
    if (ascii.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(ascii.c_str(), &end, 10);
    if (errno != 0 || end == nullptr || *end != '\0' || value < -1000000 || value > 1000000) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

[[nodiscard]] bool next_token(std::wstring_view text, std::size_t& pos, std::wstring_view& token) {
    while (pos < text.size() && (text[pos] == L' ' || text[pos] == L'\t')) {
        ++pos;
    }
    if (pos >= text.size()) {
        return false;
    }
    const std::size_t start = pos;
    while (pos < text.size() && text[pos] != L' ' && text[pos] != L'\t') {
        ++pos;
    }
    token = text.substr(start, pos - start);
    return true;
}

}  // namespace

void RuleEngine::set_rules(const std::vector<Rule>& rules) {
    g_rules.clear();
    g_rules.reserve(rules.size());
    std::size_t order = 0;
    for (const auto& rule : rules) {
        const std::wstring pattern = trim(utf8_to_wide(rule.pattern));
        if (pattern.empty()) {
            continue;
        }
        CompiledRule compiled;
        compiled.pattern = pattern;
        compiled.match = rule.match;
        compiled.case_sensitive = rule.case_sensitive;
        compiled.action = rule.action;
        compiled.priority = rule.priority;
        compiled.after_hyphen = rule.after_hyphen;
        compiled.order = order++;
        g_rules.push_back(std::move(compiled));
    }

    std::stable_sort(g_rules.begin(), g_rules.end(), [](const CompiledRule& a, const CompiledRule& b) {
        if (a.priority != b.priority) {
            return a.priority > b.priority;
        }
        return a.order < b.order;
    });
}

void RuleEngine::clear() noexcept {
    g_rules.clear();
}

RuleDecision RuleEngine::evaluate(std::wstring_view typed, std::wstring_view converted) {
    for (const auto& rule : g_rules) {
        if (!rule_matches(rule, typed, converted)) {
            continue;
        }
        return rule.action == RuleAction::Convert ? RuleDecision::Convert : RuleDecision::Keep;
    }
    return RuleDecision::NoOpinion;
}

bool RuleEngine::parse_text(
    std::wstring_view text,
    std::vector<Rule>& out,
    std::wstring& error) {
    out.clear();
    error.clear();

    std::size_t line_number = 0;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t line_end = text.find(L'\n', pos);
        const std::wstring_view raw_line =
            line_end == std::wstring_view::npos ? text.substr(pos) : text.substr(pos, line_end - pos);
        ++line_number;

        const std::wstring line = trim(raw_line);
        if (!line.empty() && line.front() != L'#') {
            std::size_t cursor = 0;
            std::wstring_view priority_token;
            std::wstring_view action_token;
            std::wstring_view match_token;
            std::wstring_view case_token;
            std::wstring_view scope_token;
            if (!next_token(line, cursor, priority_token) || !next_token(line, cursor, action_token) ||
                !next_token(line, cursor, match_token) || !next_token(line, cursor, case_token) ||
                !next_token(line, cursor, scope_token)) {
                error = L"Строка " + std::to_wstring(line_number) +
                        L": нужно 6 полей: приоритет действие сравнение регистр область шаблон";
                return false;
            }
            const std::wstring pattern = trim(std::wstring_view(line).substr(cursor));

            Rule rule;
            if (!parse_priority_token(priority_token, rule.priority)) {
                error = L"Строка " + std::to_wstring(line_number) + L": некорректный приоритет";
                return false;
            }
            if (equals_ci_ascii(action_token, L"keep")) {
                rule.action = RuleAction::Keep;
            } else if (equals_ci_ascii(action_token, L"convert")) {
                rule.action = RuleAction::Convert;
            } else {
                error = L"Строка " + std::to_wstring(line_number) +
                        L": действие должно быть keep или convert";
                return false;
            }
            if (equals_ci_ascii(match_token, L"exact")) {
                rule.match = RuleMatch::Exact;
            } else if (equals_ci_ascii(match_token, L"prefix")) {
                rule.match = RuleMatch::Prefix;
            } else if (equals_ci_ascii(match_token, L"contains")) {
                rule.match = RuleMatch::Contains;
            } else {
                error = L"Строка " + std::to_wstring(line_number) +
                        L": сравнение должно быть exact, prefix или contains";
                return false;
            }
            if (equals_ci_ascii(case_token, L"ci")) {
                rule.case_sensitive = false;
            } else if (equals_ci_ascii(case_token, L"cs")) {
                rule.case_sensitive = true;
            } else {
                error = L"Строка " + std::to_wstring(line_number) +
                        L": регистр должен быть ci или cs";
                return false;
            }
            if (equals_ci_ascii(scope_token, L"token")) {
                rule.after_hyphen = false;
            } else if (equals_ci_ascii(scope_token, L"parts")) {
                rule.after_hyphen = true;
            } else {
                error = L"Строка " + std::to_wstring(line_number) +
                        L": область должна быть token или parts";
                return false;
            }
            if (pattern.empty()) {
                error = L"Строка " + std::to_wstring(line_number) + L": пустой шаблон";
                return false;
            }
            rule.pattern = wide_to_utf8(pattern);
            out.push_back(std::move(rule));
        }

        if (line_end == std::wstring_view::npos) {
            break;
        }
        pos = line_end + 1;
    }
    return true;
}

std::wstring RuleEngine::format_text(const std::vector<Rule>& rules) {
    std::wstring out;
    for (const auto& rule : rules) {
        out += std::to_wstring(rule.priority);
        out += L' ';
        out += rule.action == RuleAction::Convert ? L"convert" : L"keep";
        out += L' ';
        switch (rule.match) {
        case RuleMatch::Exact:
            out += L"exact";
            break;
        case RuleMatch::Prefix:
            out += L"prefix";
            break;
        case RuleMatch::Contains:
            out += L"contains";
            break;
        }
        out += L' ';
        out += rule.case_sensitive ? L"cs" : L"ci";
        out += L' ';
        out += rule.after_hyphen ? L"parts" : L"token";
        out += L' ';
        out += utf8_to_wide(rule.pattern);
        out += L"\r\n";
    }
    return out;
}
