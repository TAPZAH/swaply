#pragma once

#include "config.h"

#include <Windows.h>

class PasswordGuard {
public:
    [[nodiscard]] static bool is_password_context(HWND foreground, const AppConfig& config);
    [[nodiscard]] static bool is_structural_password(HWND focus);
    static void warm_up();
    static void invalidate_cache() noexcept;
};
