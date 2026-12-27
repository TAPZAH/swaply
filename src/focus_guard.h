#pragma once

#include "config.h"

#include <Windows.h>

class FocusGuard {
public:
    [[nodiscard]] static bool should_ignore(const AppConfig& config, HWND target_window = nullptr);
};
