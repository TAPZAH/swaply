#pragma once

#include "hotkey.h"
#include "rules.h"

#include <Windows.h>

#include <cstddef>
#include <string>
#include <vector>

enum class SelectionMode {
    Auto,
    Uia,
    Clipboard,
};

struct AppProfile {
    std::string name;
    std::vector<std::string> processes;
    std::vector<std::string> titles;
    std::vector<std::string> folders;
    bool auto_switch = true;
    bool manual_hotkeys = true;
    bool full_unhook = false;
    SelectionMode selection_mode = SelectionMode::Auto;
    bool selection_mode_inherit = true;
    unsigned clipboard_timeout_ms = 0;        // 0 = inherit global
    unsigned clipboard_restore_delay_ms = 0;  // 0 = inherit global
};

struct AppConfig {
    bool enabled = true;
    bool auto_switch = true;
    bool ignore_password_fields = true;
    bool ignore_password_like_tokens = true;
    bool fix_two_upper_letters = true;
    bool fix_inverted_case = true;
    bool dont_convert_capitals = true;
    std::size_t min_word_length = 3;
    Hotkey convert_word{VK_PAUSE, false, false, false, false};
    Hotkey convert_selection{VK_PAUSE, true, false, false, false};
    Hotkey learn_word{VK_PAUSE, false, true, false, false};
    Hotkey undo_conversion{VK_PAUSE, false, false, true, false};
    bool start_with_windows = false;
    bool check_updates = true;
    bool keep_after_enter_tab = false;
    SelectionMode selection_mode = SelectionMode::Auto;
    unsigned clipboard_timeout_ms = 500;
    unsigned clipboard_restore_delay_ms = 80;
    std::vector<std::string> excluded_processes;
    std::vector<std::string> excluded_titles;
    std::vector<std::string> excluded_folders;
    std::vector<std::string> extra_en;
    std::vector<std::string> extra_ru;
    std::vector<std::string> exceptions;
    std::vector<Rule> rules;
    std::vector<AppProfile> app_profiles;

    [[nodiscard]] static AppConfig load();
    bool save() const;
    bool apply_autostart() const;
};

[[nodiscard]] std::wstring config_path();
[[nodiscard]] bool is_portable_install();
