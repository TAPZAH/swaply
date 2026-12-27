#include "focus_guard.h"

#include "app_profiles.h"
#include "password_guard.h"
#include "window_context.h"

bool FocusGuard::should_ignore(const AppConfig& config, HWND target_window) {
    const HWND foreground = target_window != nullptr ? target_window : WindowContext::foreground();
    if (foreground == nullptr) {
        return false;
    }
    if (PasswordGuard::is_password_context(foreground, config)) {
        return true;
    }
    const WindowInfo info = WindowContext::describe(foreground);
    return AppProfiles::is_excluded(config, info);
}
