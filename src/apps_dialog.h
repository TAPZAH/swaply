#pragma once

#include "config.h"

#include <Windows.h>

[[nodiscard]] bool show_apps_dialog(HWND parent, AppConfig& config);
