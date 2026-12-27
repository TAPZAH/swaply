#include "config.h"

#include "json.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace {

constexpr wchar_t kAppFolder[] = L"Swaply";
constexpr wchar_t kConfigName[] = L"config.json";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"Swaply";
// Previous product name, migrated on first start.
constexpr wchar_t kLegacyAppFolder[] = L"wxneur";
constexpr wchar_t kLegacyRunValue[] = L"wxneur";

[[nodiscard]] std::wstring appdata_dir() {
    wchar_t appdata[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }

    std::wstring dir = appdata;
    dir += L'\\';
    dir += kAppFolder;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

[[nodiscard]] std::string read_utf8_file(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 1024 * 1024) {
        CloseHandle(file);
        return {};
    }

    std::string text(static_cast<std::size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) {
        return {};
    }
    text.resize(read);
    return text;
}

[[nodiscard]] bool write_utf8_file(const std::wstring& path, std::string_view text) {
    const std::wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(
        temporary.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    const bool complete =
        text.size() <= MAXDWORD &&
        WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != FALSE &&
        written == text.size() &&
        FlushFileBuffers(file) != FALSE;
    const bool closed = CloseHandle(file) != FALSE;
    if (!complete || !closed) {
        DeleteFileW(temporary.c_str());
        return false;
    }

    if (!MoveFileExW(
            temporary.c_str(),
            path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        return false;
    }
    return true;
}

[[nodiscard]] std::string lower_ascii(std::string text) {
    for (char& ch : text) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return text;
}

bool read_bool(const JsonValue& object, const char* key, bool& out) {
    const JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_bool()) {
        return false;
    }
    out = value->as_bool();
    return true;
}

bool read_int(const JsonValue& object, const char* key, long long min_value, long long max_value, long long& out) {
    const JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_number()) {
        return false;
    }
    const long long parsed = value->as_int(min_value - 1);
    if (parsed < min_value || parsed > max_value) {
        return false;
    }
    out = parsed;
    return true;
}

bool read_string(const JsonValue& object, const char* key, std::string& out) {
    const JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_string()) {
        return false;
    }
    out = value->as_string();
    return true;
}

bool read_string_array(const JsonValue& object, const char* key, std::vector<std::string>& out) {
    const JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_array()) {
        return false;
    }
    std::vector<std::string> parsed;
    for (const auto& item : value->as_array()) {
        if (item.is_string() && !item.as_string().empty()) {
            parsed.push_back(item.as_string());
        }
    }
    out = std::move(parsed);
    return true;
}

[[nodiscard]] bool parse_selection_mode(std::string text, SelectionMode& out) {
    text = lower_ascii(std::move(text));
    if (text == "auto") {
        out = SelectionMode::Auto;
        return true;
    }
    if (text == "uia") {
        out = SelectionMode::Uia;
        return true;
    }
    if (text == "clipboard") {
        out = SelectionMode::Clipboard;
        return true;
    }
    return false;
}

[[nodiscard]] const char* selection_mode_name(SelectionMode mode) {
    switch (mode) {
    case SelectionMode::Auto:
        return "auto";
    case SelectionMode::Uia:
        return "uia";
    case SelectionMode::Clipboard:
        return "clipboard";
    }
    return "auto";
}

void read_hotkey(const JsonValue& root, const char* key, Hotkey& out) {
    std::string text;
    if (read_string(root, key, text) && !text.empty()) {
        const Hotkey parsed = Hotkey::parse(text);
        if (!parsed.empty()) {
            out = parsed;
        }
    }
}

void read_rules(const JsonValue& root, std::vector<Rule>& out) {
    const JsonValue* rules = root.find("rules");
    if (rules == nullptr || !rules->is_array()) {
        return;
    }
    std::vector<Rule> parsed;
    for (const auto& item : rules->as_array()) {
        if (!item.is_object()) {
            continue;
        }
        Rule rule;
        if (!read_string(item, "pattern", rule.pattern) || rule.pattern.empty()) {
            continue;
        }
        std::string match;
        if (read_string(item, "match", match)) {
            match = lower_ascii(std::move(match));
            if (match == "prefix") {
                rule.match = RuleMatch::Prefix;
            } else if (match == "contains") {
                rule.match = RuleMatch::Contains;
            } else {
                rule.match = RuleMatch::Exact;
            }
        }
        read_bool(item, "case_sensitive", rule.case_sensitive);
        std::string action;
        if (read_string(item, "action", action)) {
            rule.action = lower_ascii(std::move(action)) == "convert" ? RuleAction::Convert : RuleAction::Keep;
        }
        long long priority = rule.priority;
        if (read_int(item, "priority", -1000000, 1000000, priority)) {
            rule.priority = static_cast<int>(priority);
        }
        read_bool(item, "after_hyphen", rule.after_hyphen);
        parsed.push_back(std::move(rule));
    }
    out = std::move(parsed);
}

void read_profiles(const JsonValue& root, std::vector<AppProfile>& out) {
    const JsonValue* profiles = root.find("app_profiles");
    if (profiles == nullptr || !profiles->is_array()) {
        return;
    }
    std::vector<AppProfile> parsed;
    for (const auto& item : profiles->as_array()) {
        if (!item.is_object()) {
            continue;
        }
        AppProfile profile;
        read_string(item, "name", profile.name);
        read_string_array(item, "processes", profile.processes);
        read_string_array(item, "titles", profile.titles);
        read_string_array(item, "folders", profile.folders);
        read_bool(item, "auto_switch", profile.auto_switch);
        read_bool(item, "manual_hotkeys", profile.manual_hotkeys);
        read_bool(item, "full_unhook", profile.full_unhook);
        std::string selection;
        if (read_string(item, "selection_mode", selection)) {
            selection = lower_ascii(std::move(selection));
            if (selection == "default" || selection.empty()) {
                profile.selection_mode_inherit = true;
            } else {
                SelectionMode mode = SelectionMode::Auto;
                if (parse_selection_mode(selection, mode)) {
                    profile.selection_mode = mode;
                    profile.selection_mode_inherit = false;
                }
            }
        }
        long long timeout = 0;
        if (read_int(item, "clipboard_timeout_ms", 0, 60000, timeout)) {
            profile.clipboard_timeout_ms = static_cast<unsigned>(timeout);
        }
        long long delay = 0;
        if (read_int(item, "clipboard_restore_delay_ms", 0, 60000, delay)) {
            profile.clipboard_restore_delay_ms = static_cast<unsigned>(delay);
        }
        if (profile.name.empty() && profile.processes.empty() && profile.titles.empty() &&
            profile.folders.empty()) {
            continue;
        }
        parsed.push_back(std::move(profile));
    }
    out = std::move(parsed);
}

void apply_json(AppConfig& config, const JsonValue& root) {
    if (!root.is_object()) {
        return;
    }
    read_bool(root, "enabled", config.enabled);
    read_bool(root, "auto_switch", config.auto_switch);
    read_bool(root, "ignore_password_fields", config.ignore_password_fields);
    read_bool(root, "ignore_password_like_tokens", config.ignore_password_like_tokens);
    read_bool(root, "fix_two_upper_letters", config.fix_two_upper_letters);
    read_bool(root, "fix_inverted_case", config.fix_inverted_case);
    read_bool(root, "dont_convert_capitals", config.dont_convert_capitals);
    read_bool(root, "start_with_windows", config.start_with_windows);
    read_bool(root, "check_updates", config.check_updates);
    read_bool(root, "keep_after_enter_tab", config.keep_after_enter_tab);

    long long value = 0;
    if (read_int(root, "min_word_length", 2, 32, value)) {
        config.min_word_length = static_cast<std::size_t>(value);
    }
    if (read_int(root, "clipboard_timeout_ms", 50, 60000, value)) {
        config.clipboard_timeout_ms = static_cast<unsigned>(value);
    }
    if (read_int(root, "clipboard_restore_delay_ms", 0, 60000, value)) {
        config.clipboard_restore_delay_ms = static_cast<unsigned>(value);
    }
    std::string selection;
    if (read_string(root, "selection_mode", selection)) {
        SelectionMode mode = SelectionMode::Auto;
        if (parse_selection_mode(selection, mode)) {
            config.selection_mode = mode;
        }
    }
    read_hotkey(root, "convert_hotkey", config.convert_word);
    read_hotkey(root, "convert_word_hotkey", config.convert_word);
    read_hotkey(root, "convert_selection_hotkey", config.convert_selection);
    read_hotkey(root, "learn_word_hotkey", config.learn_word);
    read_hotkey(root, "undo_hotkey", config.undo_conversion);

    read_string_array(root, "excluded_processes", config.excluded_processes);
    read_string_array(root, "excluded_titles", config.excluded_titles);
    read_string_array(root, "excluded_folders", config.excluded_folders);
    read_string_array(root, "extra_en", config.extra_en);
    read_string_array(root, "extra_ru", config.extra_ru);
    read_string_array(root, "exceptions", config.exceptions);
    read_rules(root, config.rules);
    read_profiles(root, config.app_profiles);
}

JsonValue string_array_value(const std::vector<std::string>& values) {
    JsonValue::Array array;
    array.reserve(values.size());
    for (const auto& item : values) {
        array.emplace_back(item);
    }
    return JsonValue(std::move(array));
}

JsonValue rules_value(const std::vector<Rule>& rules) {
    JsonValue::Array array;
    for (const auto& rule : rules) {
        JsonValue::Object object;
        object.emplace_back("pattern", JsonValue(rule.pattern));
        object.emplace_back("match", JsonValue(rule.match == RuleMatch::Prefix ? "prefix" : (rule.match == RuleMatch::Contains ? "contains" : "exact")));
        object.emplace_back("case_sensitive", JsonValue(rule.case_sensitive));
        object.emplace_back("action", JsonValue(rule.action == RuleAction::Convert ? "convert" : "keep"));
        object.emplace_back("priority", JsonValue(static_cast<long long>(rule.priority)));
        object.emplace_back("after_hyphen", JsonValue(rule.after_hyphen));
        array.emplace_back(std::move(object));
    }
    return JsonValue(std::move(array));
}

JsonValue profiles_value(const std::vector<AppProfile>& profiles) {
    JsonValue::Array array;
    for (const auto& profile : profiles) {
        JsonValue::Object object;
        object.emplace_back("name", JsonValue(profile.name));
        object.emplace_back("processes", string_array_value(profile.processes));
        object.emplace_back("titles", string_array_value(profile.titles));
        object.emplace_back("folders", string_array_value(profile.folders));
        object.emplace_back("auto_switch", JsonValue(profile.auto_switch));
        object.emplace_back("manual_hotkeys", JsonValue(profile.manual_hotkeys));
        object.emplace_back("full_unhook", JsonValue(profile.full_unhook));
        object.emplace_back(
            "selection_mode",
            JsonValue(profile.selection_mode_inherit ? "default" : selection_mode_name(profile.selection_mode)));
        object.emplace_back("clipboard_timeout_ms", JsonValue(static_cast<long long>(profile.clipboard_timeout_ms)));
        object.emplace_back(
            "clipboard_restore_delay_ms",
            JsonValue(static_cast<long long>(profile.clipboard_restore_delay_ms)));
        array.emplace_back(std::move(object));
    }
    return JsonValue(std::move(array));
}

[[nodiscard]] bool registry_value_present(HKEY key, const wchar_t* name) {
    wchar_t value[MAX_PATH]{};
    DWORD size = sizeof(value);
    const LSTATUS status =
        RegQueryValueExW(key, name, nullptr, nullptr, reinterpret_cast<LPBYTE>(value), &size);
    return status == ERROR_SUCCESS && value[0] != L'\0';
}

[[nodiscard]] bool registry_autostart_enabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }

    const bool enabled =
        registry_value_present(key, kRunValue) || registry_value_present(key, kLegacyRunValue);
    RegCloseKey(key);
    return enabled;
}

[[nodiscard]] std::wstring exe_path() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }
    return path;
}

[[nodiscard]] std::wstring exe_dir() {
    const std::wstring exe = exe_path();
    const auto slash = exe.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return {};
    }
    return exe.substr(0, slash);
}

[[nodiscard]] bool file_exists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// Copies settings from the pre-rename %APPDATA%\wxneur folder on first start.
void migrate_legacy_config() {
    if (is_portable_install()) {
        return;
    }

    const std::wstring new_path = config_path();
    if (new_path.empty() || file_exists(new_path)) {
        return;
    }

    wchar_t appdata[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) == 0) {
        return;
    }

    const std::wstring legacy_path =
        std::wstring(appdata) + L'\\' + kLegacyAppFolder + L'\\' + kConfigName;
    if (!file_exists(legacy_path)) {
        return;
    }

    const std::string text = read_utf8_file(legacy_path);
    if (!text.empty()) {
        static_cast<void>(write_utf8_file(new_path, text));
    }
}

}  // namespace

bool is_portable_install() {
    const std::wstring dir = exe_dir();
    return !dir.empty() && file_exists(dir + L"\\portable");
}

std::wstring config_path() {
    const std::wstring dir = is_portable_install() ? exe_dir() : appdata_dir();
    if (dir.empty()) {
        return {};
    }
    return dir + L'\\' + kConfigName;
}

bool AppConfig::apply_autostart() const {
    if (is_portable_install()) {
        return true;
    }

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }

    LSTATUS status = ERROR_SUCCESS;
    if (start_with_windows) {
        const std::wstring path = exe_path();
        if (!path.empty()) {
            const std::wstring command = L'"' + path + L'"';
            const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
            status = RegSetValueExW(
                key,
                kRunValue,
                0,
                REG_SZ,
                reinterpret_cast<const BYTE*>(command.c_str()),
                bytes);
        } else {
            status = ERROR_FILE_NOT_FOUND;
        }
    } else {
        status = RegDeleteValueW(key, kRunValue);
        if (status == ERROR_FILE_NOT_FOUND) {
            status = ERROR_SUCCESS;
        }
    }

    RegDeleteValueW(key, kLegacyRunValue);

    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

AppConfig AppConfig::load() {
    AppConfig config{};
    config.excluded_processes = {"keepass.exe", "keepassxc.exe", "1password.exe"};

    migrate_legacy_config();

    const std::wstring user_path = config_path();
    std::string text = user_path.empty() ? std::string{} : read_utf8_file(user_path);

    if (text.empty()) {
        const std::wstring exe = exe_path();
        const auto slash = exe.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            text = read_utf8_file(exe.substr(0, slash) + L"\\default_config.json");
        }
    }

    if (!text.empty()) {
        JsonValue root;
        std::string error;
        if (JsonValue::parse(text, root, error)) {
            apply_json(config, root);
        }
    }

    if (!user_path.empty() && read_utf8_file(user_path).empty()) {
        config.save();
    }

    if (is_portable_install()) {
        config.start_with_windows = false;
    } else {
        config.start_with_windows = registry_autostart_enabled();
        if (config.start_with_windows) {
            // Re-register under the new value name, dropping the legacy entry.
            static_cast<void>(config.apply_autostart());
        }
    }
    return config;
}

bool AppConfig::save() const {
    const std::wstring path = config_path();
    if (path.empty()) {
        return false;
    }

    JsonValue::Object root;
    root.emplace_back("enabled", JsonValue(enabled));
    root.emplace_back("auto_switch", JsonValue(auto_switch));
    root.emplace_back("ignore_password_fields", JsonValue(ignore_password_fields));
    root.emplace_back("ignore_password_like_tokens", JsonValue(ignore_password_like_tokens));
    root.emplace_back("fix_two_upper_letters", JsonValue(fix_two_upper_letters));
    root.emplace_back("fix_inverted_case", JsonValue(fix_inverted_case));
    root.emplace_back("dont_convert_capitals", JsonValue(dont_convert_capitals));
    root.emplace_back("min_word_length", JsonValue(static_cast<long long>(min_word_length)));
    root.emplace_back("convert_word_hotkey", JsonValue(convert_word.to_string()));
    root.emplace_back("convert_selection_hotkey", JsonValue(convert_selection.to_string()));
    root.emplace_back("learn_word_hotkey", JsonValue(learn_word.to_string()));
    root.emplace_back("undo_hotkey", JsonValue(undo_conversion.to_string()));
    root.emplace_back("start_with_windows", JsonValue(start_with_windows));
    root.emplace_back("check_updates", JsonValue(check_updates));
    root.emplace_back("keep_after_enter_tab", JsonValue(keep_after_enter_tab));
    root.emplace_back("selection_mode", JsonValue(selection_mode_name(selection_mode)));
    root.emplace_back("clipboard_timeout_ms", JsonValue(static_cast<long long>(clipboard_timeout_ms)));
    root.emplace_back("clipboard_restore_delay_ms", JsonValue(static_cast<long long>(clipboard_restore_delay_ms)));
    root.emplace_back("excluded_processes", string_array_value(excluded_processes));
    root.emplace_back("excluded_titles", string_array_value(excluded_titles));
    root.emplace_back("excluded_folders", string_array_value(excluded_folders));
    root.emplace_back("extra_en", string_array_value(extra_en));
    root.emplace_back("extra_ru", string_array_value(extra_ru));
    root.emplace_back("exceptions", string_array_value(exceptions));
    root.emplace_back("rules", rules_value(rules));
    root.emplace_back("app_profiles", profiles_value(app_profiles));

    return write_utf8_file(path, JsonValue::stringify(JsonValue(std::move(root)), 2));
}
