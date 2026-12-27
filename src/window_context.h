#pragma once

#include "app_profiles.h"

#include <Windows.h>

class WindowContext {
public:
    [[nodiscard]] static WindowInfo describe(HWND window);
    [[nodiscard]] static HWND foreground();
    [[nodiscard]] static HWND focused_control(HWND window);
    [[nodiscard]] static DWORD process_id(HWND window) noexcept;
};
