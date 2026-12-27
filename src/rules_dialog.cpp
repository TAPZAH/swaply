#include "rules_dialog.h"

#include "resource.h"

#include <string>

namespace {

struct RulesDialogState {
    std::vector<Rule>* rules = nullptr;
};

[[nodiscard]] std::wstring get_edit_text(HWND hwnd, int id) {
    const HWND edit = GetDlgItem(hwnd, id);
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0) {
        return {};
    }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

void set_edit_text(HWND hwnd, int id, const std::wstring& text) {
    SetDlgItemTextW(hwnd, id, text.c_str());
}

INT_PTR CALLBACK rules_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<RulesDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<RulesDialogState*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        if (state == nullptr || state->rules == nullptr) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        set_edit_text(hwnd, IDC_EDIT_RULES, RuleEngine::format_text(*state->rules));
        return TRUE;
    }
    if (state == nullptr || state->rules == nullptr) {
        return FALSE;
    }
    if (msg == WM_COMMAND) {
        const int id = LOWORD(wparam);
        if (id == IDOK) {
            std::vector<Rule> parsed;
            std::wstring error;
            if (!RuleEngine::parse_text(get_edit_text(hwnd, IDC_EDIT_RULES), parsed, error)) {
                MessageBoxW(hwnd, error.c_str(), L"Swaply — ошибка в правилах", MB_OK | MB_ICONERROR);
                return TRUE;
            }
            *state->rules = std::move(parsed);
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

}  // namespace

bool show_rules_dialog(HWND parent, std::vector<Rule>& rules) {
    RulesDialogState state{};
    state.rules = &rules;
    const INT_PTR result = DialogBoxParamW(
        GetModuleHandleW(nullptr),
        MAKEINTRESOURCEW(IDD_RULES),
        parent,
        rules_proc,
        reinterpret_cast<LPARAM>(&state));
    return result == IDOK;
}
