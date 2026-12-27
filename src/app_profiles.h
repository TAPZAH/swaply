#pragma once

#include "config.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

struct WindowInfo {
    std::wstring process_path;
    std::wstring process_name;
    std::wstring title;
};

struct AppPolicy {
    bool excluded = false;
    bool auto_switch = true;
    bool manual_hotkeys = true;
    bool full_unhook = false;
    SelectionMode selection_mode = SelectionMode::Auto;
    unsigned clipboard_timeout_ms = 500;
    unsigned clipboard_restore_delay_ms = 80;
};

class AppProfiles {
public:
    [[nodiscard]] static AppPolicy resolve(const AppConfig& config, const WindowInfo& info);
    [[nodiscard]] static bool is_excluded(const AppConfig& config, const WindowInfo& info);

    [[nodiscard]] static bool matches_process(std::wstring_view pattern, std::wstring_view process_name);
    [[nodiscard]] static bool matches_title(std::wstring_view pattern, std::wstring_view title);
    [[nodiscard]] static bool matches_folder(std::wstring_view pattern, std::wstring_view process_path);
    [[nodiscard]] static bool wildcard_match(std::wstring_view pattern, std::wstring_view text, bool substring);

private:
    [[nodiscard]] static bool profile_matches(const AppProfile& profile, const WindowInfo& info);
    [[nodiscard]] static bool excluded_by_lists(const AppConfig& config, const WindowInfo& info);
};
