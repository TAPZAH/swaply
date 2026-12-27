#include "window_context.h"

#include "utf8.h"

#include <string>

namespace {

[[nodiscard]] std::wstring query_process_path(DWORD pid) {
    if (pid == 0) {
        return {};
    }
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        return {};
    }
    wchar_t path[4096]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok || size == 0) {
        return {};
    }
    return std::wstring(path, size);
}

[[nodiscard]] std::wstring basename_of(std::wstring_view path) {
    const auto slash = path.find_last_of(L"\\/");
    if (slash == std::wstring_view::npos) {
        return std::wstring(path);
    }
    return std::wstring(path.substr(slash + 1));
}

[[nodiscard]] std::wstring window_title(HWND window) {
    const int length = GetWindowTextLengthW(window);
    if (length <= 0) {
        return {};
    }
    std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(window, title.data(), length + 1);
    if (copied <= 0) {
        return {};
    }
    title.resize(static_cast<std::size_t>(copied));
    return title;
}

}  // namespace

DWORD WindowContext::process_id(HWND window) noexcept {
    DWORD pid = 0;
    if (window != nullptr) {
        GetWindowThreadProcessId(window, &pid);
    }
    return pid;
}

HWND WindowContext::foreground() {
    return GetForegroundWindow();
}

HWND WindowContext::focused_control(HWND window) {
    if (window == nullptr) {
        return nullptr;
    }
    const DWORD thread_id = GetWindowThreadProcessId(window, nullptr);
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    if (GetGUIThreadInfo(thread_id, &info) && info.hwndFocus != nullptr) {
        return info.hwndFocus;
    }
    return window;
}

WindowInfo WindowContext::describe(HWND window) {
    WindowInfo info;
    if (window == nullptr) {
        return info;
    }
    const DWORD pid = process_id(window);
    info.process_path = query_process_path(pid);
    info.process_name = basename_of(info.process_path);
    info.title = window_title(window);
    return info;
}
