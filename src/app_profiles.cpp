#include "app_profiles.h"

#include "utf8.h"

#include <algorithm>

namespace {

[[nodiscard]] wchar_t lower_char(wchar_t ch) noexcept {
    if (ch >= L'A' && ch <= L'Z') {
        return static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (ch >= L'А' && ch <= L'Я') {
        return static_cast<wchar_t>(ch - L'А' + L'а');
    }
    if (ch == L'Ё') {
        return L'ё';
    }
    return ch;
}

[[nodiscard]] std::wstring lower_text(std::wstring_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (const wchar_t ch : text) {
        out.push_back(lower_char(ch));
    }
    return out;
}

[[nodiscard]] std::wstring_view trim(std::wstring_view text) {
    while (!text.empty() && (text.front() == L' ' || text.front() == L'\t' || text.front() == L'\r' || text.front() == L'\n')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\t' || text.back() == L'\r' || text.back() == L'\n')) {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] bool glob_match(std::wstring_view pattern, std::wstring_view text) {
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star = std::wstring_view::npos;
    std::size_t retry = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == L'?' || lower_char(pattern[p]) == lower_char(text[t]))) {
            ++p;
            ++t;
            continue;
        }
        if (p < pattern.size() && pattern[p] == L'*') {
            star = p++;
            retry = t;
            continue;
        }
        if (star != std::wstring_view::npos) {
            p = star + 1;
            t = ++retry;
            continue;
        }
        return false;
    }
    while (p < pattern.size() && pattern[p] == L'*') {
        ++p;
    }
    return p == pattern.size();
}

[[nodiscard]] bool any_wildcard(std::wstring_view text) noexcept {
    return text.find(L'*') != std::wstring_view::npos || text.find(L'?') != std::wstring_view::npos;
}

[[nodiscard]] std::wstring normalize_path(std::wstring text) {
    for (wchar_t& ch : text) {
        if (ch == L'/') {
            ch = L'\\';
        }
    }
    while (text.size() > 1 && text.back() == L'\\' && !(text.size() == 3 && text[1] == L':')) {
        text.pop_back();
    }
    return text;
}

}  // namespace

bool AppProfiles::wildcard_match(std::wstring_view pattern, std::wstring_view text, bool substring) {
    pattern = trim(pattern);
    if (pattern.empty()) {
        return false;
    }
    const std::wstring lowered_pattern = lower_text(pattern);
    const std::wstring lowered_text = lower_text(text);
    if (!any_wildcard(lowered_pattern)) {
        if (substring) {
            return lowered_text.find(lowered_pattern) != std::wstring::npos;
        }
        return lowered_pattern == lowered_text;
    }
    if (!substring) {
        return glob_match(lowered_pattern, lowered_text);
    }
    // Attribute-like substring matching: an explicit leading/trailing '*' is optional.
    return glob_match(lowered_pattern, lowered_text);
}

bool AppProfiles::matches_process(std::wstring_view pattern, std::wstring_view process_name) {
    pattern = trim(pattern);
    if (pattern.empty() || process_name.empty()) {
        return false;
    }
    // A process pattern may be a bare basename or a full path; compare against
    // the basename for bare patterns and against the captured name otherwise.
    std::wstring_view name = pattern;
    const auto slash = pattern.find_last_of(L"\\/");
    if (slash != std::wstring_view::npos) {
        name = pattern.substr(slash + 1);
    }
    return wildcard_match(pattern, process_name, false) || wildcard_match(name, process_name, false);
}

bool AppProfiles::matches_title(std::wstring_view pattern, std::wstring_view title) {
    return wildcard_match(pattern, title, true);
}

bool AppProfiles::matches_folder(std::wstring_view pattern, std::wstring_view process_path) {
    pattern = trim(pattern);
    if (pattern.empty() || process_path.empty()) {
        return false;
    }
    const std::wstring wide_pattern = normalize_path(lower_text(pattern));
    const std::wstring path = normalize_path(lower_text(process_path));
    std::wstring prefix = wide_pattern;
    if (prefix.empty()) {
        return false;
    }
    if (prefix.back() == L'\\') {
        return path.size() >= prefix.size() && path.compare(0, prefix.size(), prefix) == 0;
    }
    if (path.size() <= prefix.size() + 1) {
        return false;
    }
    return path.compare(0, prefix.size(), prefix) == 0 && path[prefix.size()] == L'\\';
}

bool AppProfiles::excluded_by_lists(const AppConfig& config, const WindowInfo& info) {
    for (const auto& pattern : config.excluded_processes) {
        if (matches_process(utf8_to_wide(pattern), info.process_name)) {
            return true;
        }
    }
    for (const auto& pattern : config.excluded_titles) {
        if (matches_title(utf8_to_wide(pattern), info.title)) {
            return true;
        }
    }
    for (const auto& pattern : config.excluded_folders) {
        if (matches_folder(utf8_to_wide(pattern), info.process_path)) {
            return true;
        }
    }
    return false;
}

bool AppProfiles::profile_matches(const AppProfile& profile, const WindowInfo& info) {
    bool has_selector = false;
    if (!profile.processes.empty()) {
        has_selector = true;
        bool matched = false;
        for (const auto& pattern : profile.processes) {
            if (matches_process(utf8_to_wide(pattern), info.process_name)) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            return false;
        }
    }
    if (!profile.titles.empty()) {
        has_selector = true;
        bool matched = false;
        for (const auto& pattern : profile.titles) {
            if (matches_title(utf8_to_wide(pattern), info.title)) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            return false;
        }
    }
    if (!profile.folders.empty()) {
        has_selector = true;
        bool matched = false;
        for (const auto& pattern : profile.folders) {
            if (matches_folder(utf8_to_wide(pattern), info.process_path)) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            return false;
        }
    }
    return has_selector;
}

bool AppProfiles::is_excluded(const AppConfig& config, const WindowInfo& info) {
    return excluded_by_lists(config, info);
}

AppPolicy AppProfiles::resolve(const AppConfig& config, const WindowInfo& info) {
    AppPolicy policy;
    policy.auto_switch = config.auto_switch;
    policy.manual_hotkeys = true;
    policy.full_unhook = false;
    policy.selection_mode = config.selection_mode;
    policy.clipboard_timeout_ms = config.clipboard_timeout_ms;
    policy.clipboard_restore_delay_ms = config.clipboard_restore_delay_ms;

    if (excluded_by_lists(config, info)) {
        policy.excluded = true;
        policy.auto_switch = false;
        policy.manual_hotkeys = false;
        policy.full_unhook = true;
        return policy;
    }

    for (const auto& profile : config.app_profiles) {
        if (!profile_matches(profile, info)) {
            continue;
        }
        policy.auto_switch = config.auto_switch && profile.auto_switch;
        policy.manual_hotkeys = profile.manual_hotkeys;
        policy.full_unhook = profile.full_unhook;
        if (!profile.selection_mode_inherit) {
            policy.selection_mode = profile.selection_mode;
        }
        if (profile.clipboard_timeout_ms > 0) {
            policy.clipboard_timeout_ms = profile.clipboard_timeout_ms;
        }
        if (profile.clipboard_restore_delay_ms > 0) {
            policy.clipboard_restore_delay_ms = profile.clipboard_restore_delay_ms;
        }
        break;
    }
    return policy;
}
