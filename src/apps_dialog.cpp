#include "apps_dialog.h"

#include "resource.h"
#include "utf8.h"

#include <commctrl.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

struct AppsDialogState {
    AppConfig* config = nullptr;
};

struct ProfileDialogState {
    AppProfile profile;
};

[[nodiscard]] std::wstring join_lines(const std::vector<std::string>& values) {
    std::wstring text;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            text += L"\r\n";
        }
        text += utf8_to_wide(values[i]);
    }
    return text;
}

[[nodiscard]] std::wstring trim_text(std::wstring text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && (text[begin] == L' ' || text[begin] == L'\t' || text[begin] == L'\r' || text[begin] == L'\n')) {
        ++begin;
    }
    while (end > begin && (text[end - 1] == L' ' || text[end - 1] == L'\t' || text[end - 1] == L'\r' || text[end - 1] == L'\n')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

[[nodiscard]] std::vector<std::string> split_lines(const std::wstring& text) {
    std::vector<std::string> values;
    std::wstring current;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const wchar_t ch = (i < text.size()) ? text[i] : L'\n';
        if (ch == L'\r') {
            continue;
        }
        if (ch == L'\n' || i == text.size()) {
            const std::wstring item = trim_text(std::move(current));
            current.clear();
            if (!item.empty()) {
                values.push_back(wide_to_utf8(item));
            }
        } else {
            current.push_back(ch);
        }
    }
    return values;
}

void set_check(HWND hwnd, int id, bool value) {
    SendDlgItemMessageW(hwnd, id, BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0);
}

[[nodiscard]] bool get_check(HWND hwnd, int id) {
    return SendDlgItemMessageW(hwnd, id, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

[[nodiscard]] std::wstring get_text(HWND hwnd, int id) {
    const int length = GetWindowTextLengthW(GetDlgItem(hwnd, id));
    if (length <= 0) {
        return {};
    }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetDlgItemTextW(hwnd, id, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

void set_text(HWND hwnd, int id, const std::wstring& text) {
    SetDlgItemTextW(hwnd, id, text.c_str());
}

void fill_selection_combo(HWND combo, const AppProfile& profile) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Как в глобальных настройках"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Авто: UIA, затем буфер"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Только UIA"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Только буфер обмена"));
    int index = 0;
    if (!profile.selection_mode_inherit) {
        switch (profile.selection_mode) {
        case SelectionMode::Auto:
            index = 1;
            break;
        case SelectionMode::Uia:
            index = 2;
            break;
        case SelectionMode::Clipboard:
            index = 3;
            break;
        }
    }
    SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
}

INT_PTR CALLBACK profile_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<ProfileDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<ProfileDialogState*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        if (state == nullptr) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        const AppProfile& profile = state->profile;
        set_text(hwnd, IDC_EDIT_PROFILE_NAME, utf8_to_wide(profile.name));
        set_text(hwnd, IDC_EDIT_PROFILE_PROCESSES, join_lines(profile.processes));
        set_text(hwnd, IDC_EDIT_PROFILE_TITLES, join_lines(profile.titles));
        set_text(hwnd, IDC_EDIT_PROFILE_FOLDERS, join_lines(profile.folders));
        set_check(hwnd, IDC_CHK_PROFILE_AUTO, profile.auto_switch);
        set_check(hwnd, IDC_CHK_PROFILE_HOTKEYS, profile.manual_hotkeys);
        set_check(hwnd, IDC_CHK_PROFILE_UNHOOK, profile.full_unhook);
        fill_selection_combo(GetDlgItem(hwnd, IDC_CMB_PROFILE_SELECTION), profile);
        SetDlgItemInt(hwnd, IDC_EDIT_PROFILE_TIMEOUT, profile.clipboard_timeout_ms, FALSE);
        SetDlgItemInt(hwnd, IDC_EDIT_PROFILE_DELAY, profile.clipboard_restore_delay_ms, FALSE);
        return TRUE;
    }
    if (state == nullptr) {
        return FALSE;
    }
    if (msg == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == IDOK) {
            AppProfile profile = state->profile;
            profile.name = wide_to_utf8(trim_text(get_text(hwnd, IDC_EDIT_PROFILE_NAME)));
            profile.processes = split_lines(get_text(hwnd, IDC_EDIT_PROFILE_PROCESSES));
            profile.titles = split_lines(get_text(hwnd, IDC_EDIT_PROFILE_TITLES));
            profile.folders = split_lines(get_text(hwnd, IDC_EDIT_PROFILE_FOLDERS));
            if (profile.processes.empty() && profile.titles.empty() && profile.folders.empty()) {
                MessageBoxW(
                    hwnd,
                    L"Укажите хотя бы одно условие: процесс, заголовок или папку.",
                    L"Swaply — профиль приложения",
                    MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            profile.auto_switch = get_check(hwnd, IDC_CHK_PROFILE_AUTO);
            profile.manual_hotkeys = get_check(hwnd, IDC_CHK_PROFILE_HOTKEYS);
            profile.full_unhook = get_check(hwnd, IDC_CHK_PROFILE_UNHOOK);

            const int selection = static_cast<int>(SendDlgItemMessageW(
                hwnd, IDC_CMB_PROFILE_SELECTION, CB_GETCURSEL, 0, 0));
            if (selection <= 0) {
                profile.selection_mode_inherit = true;
            } else {
                profile.selection_mode_inherit = false;
                profile.selection_mode = selection == 2
                                             ? SelectionMode::Uia
                                             : (selection == 3 ? SelectionMode::Clipboard
                                                               : SelectionMode::Auto);
            }

            BOOL translated = FALSE;
            UINT value = GetDlgItemInt(hwnd, IDC_EDIT_PROFILE_TIMEOUT, &translated, FALSE);
            if (translated) {
                profile.clipboard_timeout_ms = std::min(value, 60000u);
            }
            translated = FALSE;
            value = GetDlgItemInt(hwnd, IDC_EDIT_PROFILE_DELAY, &translated, FALSE);
            if (translated) {
                profile.clipboard_restore_delay_ms = std::min(value, 60000u);
            }
            state->profile = std::move(profile);
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL || id == IDCLOSE) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
    }
    return FALSE;
}

bool show_profile_dialog(HWND parent, AppProfile& profile) {
    ProfileDialogState state{};
    state.profile = profile;
    const INT_PTR result = DialogBoxParamW(
        GetModuleHandleW(nullptr),
        MAKEINTRESOURCEW(IDD_PROFILE),
        parent,
        profile_proc,
        reinterpret_cast<LPARAM>(&state));
    if (result == IDOK) {
        profile = std::move(state.profile);
        return true;
    }
    return false;
}

[[nodiscard]] std::wstring profile_summary(const AppProfile& profile) {
    std::wstring summary;
    const auto append = [&](const wchar_t* label, const std::vector<std::string>& values) {
        if (values.empty()) {
            return;
        }
        if (!summary.empty()) {
            summary += L"; ";
        }
        summary += label;
        summary += L": ";
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i != 0) {
                summary += L", ";
            }
            summary += utf8_to_wide(values[i]);
        }
    };
    append(L"exe", profile.processes);
    append(L"title", profile.titles);
    append(L"folder", profile.folders);
    return summary;
}

void refresh_profile_list(HWND hwnd, const AppConfig& config) {
    const HWND list = GetDlgItem(hwnd, IDC_LIST_PROFILES);
    ListView_DeleteAllItems(list);
    for (std::size_t i = 0; i < config.app_profiles.size(); ++i) {
        const AppProfile& profile = config.app_profiles[i];
        std::wstring name = utf8_to_wide(profile.name);
        if (name.empty()) {
            name = L"(без названия)";
        }
        std::wstring summary = profile_summary(profile);
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = name.data();
        ListView_InsertItem(list, &item);
        ListView_SetItemText(list, static_cast<int>(i), 1, summary.data());
    }
}

int selected_profile(HWND hwnd) {
    const HWND list = GetDlgItem(hwnd, IDC_LIST_PROFILES);
    return static_cast<int>(ListView_GetNextItem(list, -1, LVNI_SELECTED));
}

INT_PTR CALLBACK apps_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<AppsDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<AppsDialogState*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        if (state == nullptr || state->config == nullptr) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        const HWND list = GetDlgItem(hwnd, IDC_LIST_PROFILES);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH;
        column.pszText = const_cast<wchar_t*>(L"Название");
        column.cx = 120;
        ListView_InsertColumn(list, 0, &column);
        column.pszText = const_cast<wchar_t*>(L"Условия применения");
        column.cx = 300;
        ListView_InsertColumn(list, 1, &column);

        const AppConfig& config = *state->config;
        set_text(hwnd, IDC_EDIT_EXCLUDED_PROCESSES, join_lines(config.excluded_processes));
        set_text(hwnd, IDC_EDIT_EXCLUDED_TITLES, join_lines(config.excluded_titles));
        set_text(hwnd, IDC_EDIT_EXCLUDED_FOLDERS, join_lines(config.excluded_folders));
        refresh_profile_list(hwnd, config);
        return TRUE;
    }
    if (state == nullptr || state->config == nullptr) {
        return FALSE;
    }

    if (msg == WM_NOTIFY) {
        const auto* header = reinterpret_cast<const NMHDR*>(lparam);
        if (header != nullptr && header->idFrom == IDC_LIST_PROFILES && header->code == NM_DBLCLK) {
            const int index = selected_profile(hwnd);
            if (index >= 0 && static_cast<std::size_t>(index) < state->config->app_profiles.size()) {
                AppProfile profile = state->config->app_profiles[static_cast<std::size_t>(index)];
                if (show_profile_dialog(hwnd, profile)) {
                    state->config->app_profiles[static_cast<std::size_t>(index)] = std::move(profile);
                    refresh_profile_list(hwnd, *state->config);
                }
            }
            return TRUE;
        }
    }

    if (msg == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == IDOK) {
            AppConfig& config = *state->config;
            config.excluded_processes = split_lines(get_text(hwnd, IDC_EDIT_EXCLUDED_PROCESSES));
            config.excluded_titles = split_lines(get_text(hwnd, IDC_EDIT_EXCLUDED_TITLES));
            config.excluded_folders = split_lines(get_text(hwnd, IDC_EDIT_EXCLUDED_FOLDERS));
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL || id == IDCLOSE) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        if (id == IDC_BTN_PROFILE_ADD) {
            AppProfile profile;
            if (show_profile_dialog(hwnd, profile)) {
                state->config->app_profiles.push_back(std::move(profile));
                refresh_profile_list(hwnd, *state->config);
            }
            return TRUE;
        }
        if (id == IDC_BTN_PROFILE_EDIT) {
            const int index = selected_profile(hwnd);
            if (index < 0 || static_cast<std::size_t>(index) >= state->config->app_profiles.size()) {
                return TRUE;
            }
            AppProfile profile = state->config->app_profiles[static_cast<std::size_t>(index)];
            if (show_profile_dialog(hwnd, profile)) {
                state->config->app_profiles[static_cast<std::size_t>(index)] = std::move(profile);
                refresh_profile_list(hwnd, *state->config);
            }
            return TRUE;
        }
        if (id == IDC_BTN_PROFILE_DELETE) {
            const int index = selected_profile(hwnd);
            if (index < 0 || static_cast<std::size_t>(index) >= state->config->app_profiles.size()) {
                return TRUE;
            }
            if (MessageBoxW(
                    hwnd,
                    L"Удалить выбранный профиль?",
                    L"Swaply — профиль приложения",
                    MB_YESNO | MB_ICONQUESTION) == IDYES) {
                auto& profiles = state->config->app_profiles;
                profiles.erase(profiles.begin() + index);
                refresh_profile_list(hwnd, *state->config);
            }
            return TRUE;
        }
    }
    return FALSE;
}

}  // namespace

bool show_apps_dialog(HWND parent, AppConfig& config) {
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    AppConfig draft = config;
    AppsDialogState state{};
    state.config = &draft;
    const INT_PTR result = DialogBoxParamW(
        GetModuleHandleW(nullptr),
        MAKEINTRESOURCEW(IDD_APPS),
        parent,
        apps_proc,
        reinterpret_cast<LPARAM>(&state));
    if (result == IDOK) {
        config = std::move(draft);
        return true;
    }
    return false;
}
