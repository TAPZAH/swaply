#pragma once

#include "rules.h"

#include <Windows.h>

#include <vector>

[[nodiscard]] bool show_rules_dialog(HWND parent, std::vector<Rule>& rules);
