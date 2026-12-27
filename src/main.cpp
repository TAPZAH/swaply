/* Swaply — свободный переключатель раскладки для Windows.
 * Copyright (C) 2026 Tap3ah
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "app_profiles.h"
#include "config.h"
#include "hook_manager.h"
#include "input_sim.h"
#include "layout_detector.h"
#include "password_guard.h"
#include "resource.h"
#include "rules.h"
#include "settings_dialog.h"
#include "text_tracker.h"
#include "translator.h"
#include "tray_icon.h"
#include "updater.h"
#include "version.h"
#include "window_context.h"

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include <objbase.h>

namespace {

constexpr wchar_t kWindowClassName[] = L"Swaply.HiddenTrayWindow";
constexpr wchar_t kInstanceMutexName[] = L"Local\\Swaply.single_instance";
constexpr UINT update_check_message = WM_APP + 4;
constexpr UINT policy_changed_message = WM_APP + 6;
constexpr UINT_PTR policy_timer_id = 1;
constexpr UINT policy_timer_ms = 200;
std::atomic<bool> g_policy_event_pending{false};

[[noreturn]] void throw_last_error(const char* what) {
    throw std::system_error(
        static_cast<int>(GetLastError()),
        std::system_category(),
        what);
}

class SingleInstance {
public:
    SingleInstance() {
        mutex_ = CreateMutexW(nullptr, TRUE, kInstanceMutexName);
        already_running_ = mutex_ != nullptr && GetLastError() == ERROR_ALREADY_EXISTS;
    }

    ~SingleInstance() {
        if (mutex_ != nullptr) {
            if (!already_running_) {
                ReleaseMutex(mutex_);
            }
            CloseHandle(mutex_);
        }
    }

    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    [[nodiscard]] bool already_running() const noexcept { return already_running_; }

private:
    HANDLE mutex_ = nullptr;
    bool already_running_ = false;
};

class WindowClass {
public:
    WindowClass(HINSTANCE instance, WNDPROC wnd_proc) : instance_(instance) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = instance_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APPICON));
        if (wc.hIcon == nullptr) {
            wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        }
        wc.lpszClassName = kWindowClassName;

        if (RegisterClassExW(&wc) == 0) {
            throw_last_error("RegisterClassExW failed");
        }
    }

    ~WindowClass() {
        UnregisterClassW(kWindowClassName, instance_);
    }

    WindowClass(const WindowClass&) = delete;
    WindowClass& operator=(const WindowClass&) = delete;

private:
    HINSTANCE instance_;
};

class HiddenWindow {
public:
    HiddenWindow(HINSTANCE instance, const wchar_t* class_name) {
        hwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW,
            class_name,
            L"Swaply " SWAPLY_VERSION_STRW,
            WS_POPUP,
            0,
            0,
            0,
            0,
            nullptr,
            nullptr,
            instance,
            nullptr);

        if (hwnd_ == nullptr) {
            throw_last_error("CreateWindowExW failed");
        }
    }

    ~HiddenWindow() {
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            DestroyWindow(hwnd_);
        }
    }

    HiddenWindow(const HiddenWindow&) = delete;
    HiddenWindow& operator=(const HiddenWindow&) = delete;

    [[nodiscard]] HWND get() const noexcept { return hwnd_; }

private:
    HWND hwnd_ = nullptr;
};

struct LastConversion {
    std::wstring original;
    std::wstring converted;
    Translator::Layout source = Translator::Layout::En;
    Translator::Layout target = Translator::Layout::Ru;
    UINT terminator = 0;
    HWND window = nullptr;
    bool valid = false;

    void clear() noexcept {
        original.clear();
        converted.clear();
        terminator = 0;
        window = nullptr;
        valid = false;
    }

    void invert() {
        std::swap(original, converted);
        std::swap(source, target);
    }

    [[nodiscard]] std::size_t delete_count() const noexcept {
        return converted.size() + (terminator != 0 ? 1 : 0);
    }
};

struct AppState {
    AppConfig* config = nullptr;
    TrayIcon* tray = nullptr;
    HookManager* hook = nullptr;
    TextTracker* tracker = nullptr;
    LastConversion last{};
    UINT taskbar_created = 0;
    HWND window = nullptr;
    std::atomic<bool> update_check_running{false};
    HWND active_window = nullptr;
    HWND active_focus = nullptr;
    AppPolicy active_policy{};
    bool active_capture = false;
    bool active_auto = false;
    bool active_hotkeys = false;
    bool active_full_unhook = false;
    bool draining = false;
};

void start_update_check(AppState& state, bool silent) {
    if (state.window == nullptr || state.update_check_running.exchange(true)) {
        return;
    }

    const HWND owner = state.window;
    std::thread([owner, silent]() {
        auto* info = new UpdateInfo(Updater::check());
        if (!PostMessageW(owner, update_check_message, silent ? 1 : 0, reinterpret_cast<LPARAM>(info))) {
            delete info;
        }
    }).detach();
}

[[nodiscard]] std::wstring display_version(std::wstring version) {
    if (!version.empty() && (version[0] == L'v' || version[0] == L'V')) {
        version.erase(0, 1);
    }
    std::replace(version.begin(), version.end(), L'-', L' ');
    return version;
}

[[nodiscard]] std::wstring format_release_notes(std::wstring_view body) {
    std::wstring_view section = body;
    constexpr std::wstring_view heading = L"Что нового";
    const auto heading_pos = section.find(heading);
    if (heading_pos != std::wstring_view::npos) {
        section = section.substr(heading_pos + heading.size());
    }
    constexpr std::wstring_view footer = L"Горячие клавиши";
    const auto footer_pos = section.find(footer);
    if (footer_pos != std::wstring_view::npos) {
        section = section.substr(0, footer_pos);
    }

    std::wstring result;
    std::wstring line;
    const auto flush = [&]() {
        std::size_t begin = 0;
        std::size_t end = line.size();
        while (begin < end && std::iswspace(line[begin])) {
            ++begin;
        }
        while (end > begin && std::iswspace(line[end - 1])) {
            --end;
        }

        std::wstring text;
        for (std::size_t i = begin; i < end; ++i) {
            const wchar_t ch = line[i];
            if (ch == L'`') {
                continue;
            }
            if (ch == L'*' && i + 1 < end && line[i + 1] == L'*') {
                ++i;
                continue;
            }
            if (ch == L'#' && text.empty()) {
                continue;
            }
            text.push_back(ch);
        }
        while (!text.empty() && std::iswspace(text.back())) {
            text.pop_back();
        }
        if (text.empty()) {
            return;
        }
        if (!result.empty()) {
            result.push_back(L'\n');
        }
        result += text;
    };

    for (const wchar_t ch : section) {
        if (ch == L'\n') {
            flush();
            line.clear();
        } else if (ch != L'\r') {
            line.push_back(ch);
        }
    }
    flush();

    constexpr std::size_t max_notes = 1400;
    if (result.size() > max_notes) {
        result.resize(max_notes);
        result += L"…";
    }
    return result;
}

void handle_update_result(AppState& state, const UpdateInfo& info, bool silent) {
    state.update_check_running.store(false);

    if (info.available) {
        std::wstring text =
            L"Доступна новая версия Swaply " + display_version(info.version) + L".\n\n";
        const std::wstring notes = format_release_notes(info.notes);
        if (!notes.empty()) {
            text += L"Что нового:\n" + notes + L"\n\n";
        }
        text += L"Установить обновление сейчас? Программа будет закрыта, установщик поставит новую версию и перезапустит Swaply.";
        if (MessageBoxW(
                state.window, text.c_str(), L"Обновление Swaply",
                MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            if (!Updater::download_and_run(info.url)) {
                MessageBoxW(
                    state.window, L"Не удалось скачать или запустить установщик.",
                    L"Swaply — ошибка", MB_OK | MB_ICONERROR);
            } else if (state.window != nullptr && IsWindow(state.window)) {
                DestroyWindow(state.window);
            }
        }
        return;
    }

    if (!silent) {
        const wchar_t* text = info.check_failed
                                  ? L"Не удалось проверить обновления. Проверьте подключение к интернету."
                                  : L"Установлена последняя версия Swaply.";
        MessageBoxW(state.window, text, L"Обновление Swaply", MB_OK | MB_ICONINFORMATION);
    }
}

void sync_tray(AppState& state) {
    if (state.tray != nullptr && state.config != nullptr) {
        state.tray->set_menu_state(
            state.config->enabled,
            state.config->auto_switch,
            state.config->start_with_windows,
            state.config->keep_after_enter_tab);
    }
}

void clear_dynamic_state(AppState& state) {
    if (state.hook != nullptr) {
        state.hook->clear_queue();
    }
    if (state.tracker != nullptr) {
        state.tracker->clear();
    }
    state.last.clear();
}

void refresh_policy(AppState& state, bool force) {
    if (state.config == nullptr || state.hook == nullptr) {
        return;
    }

    const HWND foreground = WindowContext::foreground();
    if (foreground == nullptr) {
        if (state.active_window != nullptr) {
            clear_dynamic_state(state);
        }
        state.hook->set_policy(nullptr, false, false, false);
        state.active_window = nullptr;
        state.active_focus = nullptr;
        state.active_capture = false;
        state.active_auto = false;
        state.active_hotkeys = false;
        state.active_full_unhook = false;
        return;
    }

    const HWND focus = WindowContext::focused_control(foreground);
    if (force || foreground != state.active_window || focus != state.active_focus) {
        PasswordGuard::invalidate_cache();
    }
    state.active_focus = focus;

    const WindowInfo info = WindowContext::describe(foreground);
    AppPolicy policy = AppProfiles::resolve(*state.config, info);
    const bool own_process = WindowContext::process_id(foreground) == GetCurrentProcessId();
    const bool full_unhook = policy.full_unhook && !own_process;

    if (full_unhook) {
        if (!state.hook->suspended()) {
            state.hook->suspend();
        }
        state.hook->set_policy(nullptr, false, false, false);
        const bool changed = force || state.active_window != foreground || !state.active_full_unhook ||
                             state.active_capture;
        if (changed) {
            clear_dynamic_state(state);
        }
        policy.auto_switch = false;
        policy.manual_hotkeys = false;
        policy.full_unhook = true;
        state.active_window = foreground;
        state.active_focus = focus;
        state.active_policy = policy;
        state.active_capture = false;
        state.active_auto = false;
        state.active_hotkeys = false;
        state.active_full_unhook = true;
        return;
    }

    if (state.hook->suspended()) {
        if (!state.hook->resume()) {
            state.hook->set_policy(nullptr, false, false, false);
            state.active_window = nullptr;
            state.active_capture = false;
            state.active_auto = false;
            state.active_hotkeys = false;
            state.active_full_unhook = false;
            return;
        }
        clear_dynamic_state(state);
        force = true;
    }
    if (force) {
        clear_dynamic_state(state);
    }

    bool protected_context = false;
    if (!own_process && state.config->enabled && state.config->ignore_password_fields) {
        protected_context = PasswordGuard::is_password_context(foreground, *state.config);
    }

    const bool auto_allowed = state.config->enabled && policy.auto_switch && !own_process && !protected_context;
    const bool hotkeys_allowed =
        state.config->enabled && policy.manual_hotkeys && !own_process && !protected_context;
    const bool capture = state.config->enabled && !own_process && !protected_context &&
                         (auto_allowed || hotkeys_allowed);
    policy.auto_switch = auto_allowed;
    policy.manual_hotkeys = hotkeys_allowed;
    policy.full_unhook = false;

    const bool changed = state.active_window != foreground || state.active_capture != capture ||
                         state.active_auto != auto_allowed || state.active_hotkeys != hotkeys_allowed ||
                         state.active_full_unhook;
    if (changed) {
        clear_dynamic_state(state);
    }

    state.active_window = foreground;
    state.active_focus = focus;
    state.active_policy = policy;
    state.active_capture = capture;
    state.active_auto = auto_allowed;
    state.active_hotkeys = hotkeys_allowed;
    state.active_full_unhook = false;
    state.hook->set_policy(foreground, capture, hotkeys_allowed, auto_allowed);
}

void apply_runtime_config(AppState& state) {
    if (state.config == nullptr) {
        return;
    }

    LayoutDetector::set_user_words(state.config->extra_en, state.config->extra_ru);
    LayoutDetector::set_exceptions(state.config->exceptions);
    LayoutDetector::BehaviorOptions options;
    options.fix_two_upper_letters = state.config->fix_two_upper_letters;
    options.fix_inverted_case = state.config->fix_inverted_case;
    options.dont_convert_capitals = state.config->dont_convert_capitals;
    options.ignore_password_like_tokens = state.config->ignore_password_like_tokens;
    LayoutDetector::set_behavior_options(options);
    RuleEngine::set_rules(state.config->rules);
    if (state.hook != nullptr) {
        state.hook->set_enabled(state.config->enabled);
        state.hook->set_eat_delimiters(state.config->enabled && state.config->auto_switch);
        state.hook->set_hotkeys(
            state.config->convert_word.pack(),
            state.config->convert_selection.pack(),
            state.config->learn_word.pack(),
            state.config->undo_conversion.pack());
    }
    sync_tray(state);
    refresh_policy(state, true);
}

[[nodiscard]] std::string wide_to_utf8(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

void learn_current_word(AppState& state) {
    if (state.config == nullptr || state.tracker == nullptr || state.tracker->empty()) {
        return;
    }

    const std::string word = wide_to_utf8(state.tracker->current_word());
    if (word.empty()) {
        return;
    }

    auto& extra = (state.tracker->source_layout() == Translator::Layout::Ru)
                      ? state.config->extra_ru
                      : state.config->extra_en;
    if (std::find(extra.begin(), extra.end(), word) == extra.end()) {
        extra.push_back(word);
        if (std::find(state.config->exceptions.begin(), state.config->exceptions.end(), word) ==
            state.config->exceptions.end()) {
            state.config->exceptions.push_back(word);
        }
        state.config->save();
        LayoutDetector::set_user_words(state.config->extra_en, state.config->extra_ru);
        LayoutDetector::set_exceptions(state.config->exceptions);
    }
    state.tracker->clear();
    MessageBeep(MB_OK);
}

void remember_conversion(
    AppState& state,
    std::wstring original,
    std::wstring converted,
    Translator::Layout source,
    Translator::Layout target,
    UINT terminator,
    HWND window) {
    if (original.empty() || original == converted) {
        state.last.clear();
        return;
    }

    state.last.original = std::move(original);
    state.last.converted = std::move(converted);
    state.last.source = source;
    state.last.target = target;
    state.last.terminator = terminator;
    state.last.window = window;
    state.last.valid = true;
}

void undo_last_conversion(AppState& state) {
    if (!state.last.valid) {
        return;
    }

    const HWND target = state.last.window != nullptr ? state.last.window : GetForegroundWindow();
    if (target == nullptr || target != GetForegroundWindow()) {
        state.last.clear();
        return;
    }

    if (!InputSimulator::replace_text(
            target,
            state.last.delete_count(),
            state.last.original,
            state.last.terminator,
            state.last.source)) {
        state.last.clear();
        return;
    }

    state.last.invert();
    if (state.tracker != nullptr) {
        state.tracker->clear();
    }
}

bool convert_current_word(AppState& state, bool auto_convert) {
    if (state.tracker == nullptr) {
        return false;
    }

    TextTracker& tracker = *state.tracker;
    const std::wstring word = tracker.current_word();
    if (word.empty()) {
        return false;
    }
    const HWND target_window = tracker.target_window();
    if (target_window == nullptr || target_window != GetForegroundWindow()) {
        tracker.clear();
        state.last.clear();
        return false;
    }

    const auto source = tracker.source_layout();
    const bool was_finalized = tracker.finalized();
    std::wstring output;
    Translator::Layout target_layout = Translator::opposite(source);
    bool layout_switch = true;

    if (auto_convert) {
        const LayoutDetector::WordDecision decision = tracker.plan_auto(tracker.terminator() == 0);
        if (!decision.switch_layout && !decision.rewrite_case) {
            return false;
        }
        output = decision.output;
        layout_switch = decision.switch_layout;
        target_layout = layout_switch ? Translator::opposite(source) : source;
    } else {
        output = tracker.converted_word();
    }

    if (output.empty()) {
        tracker.clear();
        state.last.clear();
        return false;
    }

    if (!auto_convert && output == word) {
        state.last.clear();
        InputSimulator::activate_layout(target_layout);
        return false;
    }

    // A finalized word already has its delimiter in the document, so a manual
    // conversion must delete it too. An auto conversion at a delimiter had the
    // delimiter swallowed, so it only deletes the word itself.
    const UINT terminator = (auto_convert || was_finalized) ? tracker.terminator() : 0;
    const std::size_t delete_count = word.size() + ((!auto_convert && was_finalized) ? 1 : 0);

    if (!InputSimulator::replace_text(target_window, delete_count, output, terminator, target_layout)) {
        tracker.clear();
        state.last.clear();
        return false;
    }
    remember_conversion(state, word, output, source, target_layout, terminator, target_window);

    if (terminator != 0) {
        // Word ended at a delimiter (auto) or was converted via the hotkey after
        // it: keep word + delimiter so the hotkey can keep toggling the layout.
        tracker.finalize(output, terminator, target_layout);
    } else {
        // Early prefix match: keep the word so the rest can be typed in the
        // already switched layout.
        tracker.assign_converted(output, target_layout);
    }
    return true;
}

SelectionOptions current_selection_options(const AppState& state) {
    SelectionOptions options;
    options.mode = state.active_policy.selection_mode;
    options.clipboard_timeout_ms = state.active_policy.clipboard_timeout_ms;
    options.clipboard_restore_delay_ms = state.active_policy.clipboard_restore_delay_ms;
    return options;
}

void drain_key_queue(AppState& state) {
    if (state.hook == nullptr || state.tracker == nullptr || state.draining) {
        return;
    }

    state.draining = true;
    state.hook->begin_drain();
    bool deferred_auto_convert = false;
    HookManager::KeyEvent event{};
    const auto is_swallowed_delimiter = [](const HookManager::KeyEvent& key) {
        if (key.wparam != WM_KEYDOWN && key.wparam != WM_SYSKEYDOWN) {
            return false;
        }
        if (key.ctrl || key.alt || key.win || key.shift) {
            return false;
        }
        const UINT vk = key.info.vkCode;
        return vk == VK_SPACE || vk == VK_RETURN || vk == VK_TAB;
    };

    while (state.hook->try_pop(event)) {
        const auto action = state.tracker->on_key(event);
        bool delimiter_consumed = false;
        switch (action) {
        case TextTracker::Action::ConvertWord:
            static_cast<void>(convert_current_word(state, false));
            break;
        case TextTracker::Action::AutoConvert:
            if (state.tracker->terminator() == 0 && state.hook->has_pending_events()) {
                deferred_auto_convert = true;
            } else {
                const bool converted = convert_current_word(state, true);
                deferred_auto_convert = false;
                delimiter_consumed = converted && state.tracker->terminator() != 0;
            }
            break;
        case TextTracker::Action::ConvertSelection:
            static_cast<void>(InputSimulator::convert_selection(current_selection_options(state)));
            state.last.clear();
            if (state.tracker != nullptr) {
                state.tracker->clear();
            }
            break;
        case TextTracker::Action::LearnWord:
            learn_current_word(state);
            break;
        case TextTracker::Action::Undo:
            if (state.last.valid) {
                undo_last_conversion(state);
            } else {
                static_cast<void>(InputSimulator::convert_selection(current_selection_options(state)));
                state.last.clear();
                if (state.tracker != nullptr) {
                    state.tracker->clear();
                }
            }
            break;
        case TextTracker::Action::DiscardUndo:
            state.last.clear();
            break;
        case TextTracker::Action::None:
            break;
        }
        if (is_swallowed_delimiter(event) && !delimiter_consumed &&
            state.config != nullptr && state.config->enabled && state.config->auto_switch &&
            event.auto_switch_allowed) {
            InputSimulator::send_virtual_key(event.info.vkCode);
        }
    }

    if (deferred_auto_convert && state.tracker->should_auto_convert()) {
        static_cast<void>(convert_current_word(state, true));
    }
    state.draining = false;
}

bool handle_command(AppState& state, HWND hwnd, WPARAM wparam) {
    if (state.config == nullptr) {
        return false;
    }

    switch (LOWORD(wparam)) {
    case TrayIcon::enabled_command_id:
        state.config->enabled = !state.config->enabled;
        state.config->save();
        apply_runtime_config(state);
        return true;
    case TrayIcon::auto_switch_command_id:
        state.config->auto_switch = !state.config->auto_switch;
        state.config->save();
        apply_runtime_config(state);
        return true;
    case TrayIcon::enter_tab_command_id:
        state.config->keep_after_enter_tab = !state.config->keep_after_enter_tab;
        state.config->save();
        sync_tray(state);
        return true;
    case TrayIcon::undo_command_id:
        undo_last_conversion(state);
        return true;
    case TrayIcon::about_command_id:
        show_about_dialog(hwnd);
        return true;
    case TrayIcon::update_command_id:
        start_update_check(state, false);
        return true;
    case TrayIcon::settings_command_id:
        if (show_settings_dialog(hwnd, *state.config)) {
            state.config->save();
            state.config->apply_autostart();
            apply_runtime_config(state);
        }
        return true;
    case TrayIcon::autostart_command_id:
        if (is_portable_install()) {
            return true;
        }
        state.config->start_with_windows = !state.config->start_with_windows;
        state.config->apply_autostart();
        state.config->save();
        sync_tray(state);
        return true;
    case TrayIcon::exit_command_id:
        DestroyWindow(hwnd);
        return true;
    default:
        return false;
    }
}

LRESULT CALLBACK hidden_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<AppState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (state != nullptr) {
        if (state->draining &&
            (msg == HookManager::queue_message || msg == policy_changed_message ||
             msg == HookManager::reset_message || (msg == WM_TIMER && wparam == policy_timer_id))) {
            if (msg == policy_changed_message) {
                g_policy_event_pending.store(false, std::memory_order_relaxed);
            }
            return 0;
        }
        if (msg == HookManager::queue_message) {
            drain_key_queue(*state);
            return 0;
        }

        if (msg == policy_changed_message) {
            g_policy_event_pending.store(false, std::memory_order_relaxed);
            refresh_policy(*state, false);
            return 0;
        }

        if (msg == WM_TIMER && wparam == policy_timer_id) {
            refresh_policy(*state, false);
            return 0;
        }

        if (msg == update_check_message) {
            const std::unique_ptr<UpdateInfo> info(reinterpret_cast<UpdateInfo*>(lparam));
            if (info != nullptr) {
                handle_update_result(*state, *info, wparam != 0);
            }
            return 0;
        }

        if (msg == HookManager::reset_message) {
            if (state->tracker != nullptr) {
                state->tracker->clear();
            }
            state->last.clear();
            return 0;
        }

        if (msg == WM_COMMAND && handle_command(*state, hwnd, wparam)) {
            return 0;
        }

        if (state->taskbar_created != 0 && msg == state->taskbar_created) {
            if (state->tray != nullptr) {
                state->tray->restore_after_explorer_restart();
            }
            return 0;
        }

        if (state->tray != nullptr && state->tray->handle_message(msg, wparam, lparam)) {
            return 0;
        }
    }

    if (msg == WM_DESTROY) {
        if (state != nullptr && state->hook != nullptr) {
            state->hook->uninstall();
        }
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

HWND g_policy_notify_window = nullptr;

void CALLBACK policy_win_event(
    HWINEVENTHOOK,
    DWORD event,
    HWND hwnd,
    LONG id_object,
    LONG id_child,
    DWORD,
    DWORD) {
    static_cast<void>(id_object);
    static_cast<void>(id_child);
    if (g_policy_notify_window == nullptr) {
        return;
    }
    if (event == EVENT_OBJECT_FOCUS) {
        const HWND foreground = GetForegroundWindow();
        HWND root = hwnd != nullptr ? GetAncestor(hwnd, GA_ROOT) : nullptr;
        if (root == nullptr) {
            root = hwnd;
        }
        if (foreground == nullptr || root != foreground) {
            return;
        }
    }
    bool expected = false;
    if (!g_policy_event_pending.compare_exchange_strong(expected, true, std::memory_order_relaxed)) {
        return;
    }
    if (!PostMessageW(g_policy_notify_window, policy_changed_message, 0, 0)) {
        g_policy_event_pending.store(false, std::memory_order_relaxed);
    }
}

class ForegroundEvents {
public:
    explicit ForegroundEvents(HWND notify_window) : notify_window_(notify_window) {
        g_policy_notify_window = notify_window_;
        foreground_hook_ = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND,
            EVENT_SYSTEM_FOREGROUND,
            nullptr,
            policy_win_event,
            0,
            0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        focus_hook_ = SetWinEventHook(
            EVENT_OBJECT_FOCUS,
            EVENT_OBJECT_FOCUS,
            nullptr,
            policy_win_event,
            0,
            0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }

    ~ForegroundEvents() {
        if (foreground_hook_ != nullptr) {
            UnhookWinEvent(foreground_hook_);
        }
        if (focus_hook_ != nullptr) {
            UnhookWinEvent(focus_hook_);
        }
        if (g_policy_notify_window == notify_window_) {
            g_policy_notify_window = nullptr;
        }
        g_policy_event_pending.store(false, std::memory_order_relaxed);
    }

    ForegroundEvents(const ForegroundEvents&) = delete;
    ForegroundEvents& operator=(const ForegroundEvents&) = delete;

private:
    HWND notify_window_ = nullptr;
    HWINEVENTHOOK foreground_hook_ = nullptr;
    HWINEVENTHOOK focus_hook_ = nullptr;
};

int run(HINSTANCE instance) {
    SingleInstance instance_guard;
    if (instance_guard.already_running()) {
        return 0;
    }

    AppConfig config = AppConfig::load();
    LayoutDetector::load_bundled_dictionaries();
    LayoutDetector::set_user_words(config.extra_en, config.extra_ru);
    LayoutDetector::set_exceptions(config.exceptions);

    WindowClass window_class(instance, hidden_wnd_proc);
    HiddenWindow window(instance, kWindowClassName);

    TrayIcon tray(instance, window.get());
    HookManager hook(window.get());
    TextTracker tracker(config);

    AppState state{};
    state.config = &config;
    state.tray = &tray;
    state.hook = &hook;
    state.tracker = &tracker;
    state.window = window.get();
    state.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    InputSimulator::restore_system_layouts();
    PasswordGuard::warm_up();
    ForegroundEvents foreground_events(window.get());
    SetTimer(window.get(), policy_timer_id, policy_timer_ms, nullptr);
    apply_runtime_config(state);
    SetWindowLongPtrW(window.get(), GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    if (config.check_updates) {
        start_update_check(state, true);
    }

    MSG msg{};
    while (true) {
        const BOOL result = GetMessageW(&msg, nullptr, 0, 0);
        if (result == 0) {
            break;
        }
        if (result == -1) {
            SetWindowLongPtrW(window.get(), GWLP_USERDATA, 0);
            if (IsWindow(window.get())) {
                DestroyWindow(window.get());
            }
            return 1;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return static_cast<int>(msg.wParam);
}

}  // namespace

class ComInit {
public:
    ComInit() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        initialized_ = hr == S_OK || hr == S_FALSE;
    }

    ~ComInit() {
        if (initialized_) {
            CoUninitialize();
        }
    }

    ComInit(const ComInit&) = delete;
    ComInit& operator=(const ComInit&) = delete;

private:
    bool initialized_ = false;
};

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    try {
        ComInit com;
        return run(instance);
    } catch (const std::exception& ex) {
        const std::string what = ex.what();
        const std::wstring message(what.begin(), what.end());
        MessageBoxW(nullptr, message.c_str(), L"Swaply — ошибка", MB_OK | MB_ICONERROR);
        return 1;
    }
}
