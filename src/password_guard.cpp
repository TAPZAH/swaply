#include "password_guard.h"

#include "window_context.h"

#include <objbase.h>
#include <UIAutomation.h>
#include <ole2.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace {

constexpr LRESULT kEmGetPasswordChar = 0x00D2;
constexpr DWORD kStructuralTimeoutMs = 30;
constexpr unsigned kUiaTimeoutMs = 140;

[[nodiscard]] std::wstring lower_ascii(std::wstring text) {
    for (wchar_t& ch : text) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
    }
    return text;
}

class UiaWorker {
public:
    struct QueryResult {
        bool completed = false;
        bool is_password = false;
    };

    static UiaWorker& instance() {
        static UiaWorker* worker = new UiaWorker();
        return *worker;
    }

    QueryResult query(HWND focus, unsigned timeout_ms) {
        std::unique_lock lock(mutex_);
        if (request_id_ != completed_id_) {
            // Previous UIA call is still blocked in another process. Fail closed.
            return {};
        }
        const std::uint64_t id = ++next_request_;
        request_id_ = id;
        request_focus_ = focus;
        cv_worker_.notify_all();
        if (!cv_caller_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&]() {
                return completed_id_ == id;
            })) {
            return {};
        }
        return QueryResult{true, result_password_};
    }

private:
    UiaWorker() {
        std::thread([this]() { worker_main(); }).detach();
    }

    void worker_main() {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IUIAutomation* automation = nullptr;
        if (SUCCEEDED(init)) {
            static_cast<void>(CoCreateInstance(
                CLSID_CUIAutomation,
                nullptr,
                CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&automation)));
        }

        std::uint64_t handled = 0;
        while (true) {
            std::uint64_t id = 0;
            HWND focus = nullptr;
            {
                std::unique_lock lock(mutex_);
                cv_worker_.wait(lock, [&]() { return request_id_ != handled; });
                id = request_id_;
                focus = request_focus_;
                handled = id;
            }
            static_cast<void>(focus);

            bool is_password = false;
            if (automation != nullptr) {
                IUIAutomationElement* element = nullptr;
                if (SUCCEEDED(automation->GetFocusedElement(&element)) && element != nullptr) {
                    VARIANT value;
                    VariantInit(&value);
                    if (SUCCEEDED(element->GetCurrentPropertyValue(UIA_IsPasswordPropertyId, &value))) {
                        if (value.vt == VT_BOOL && value.boolVal != VARIANT_FALSE) {
                            is_password = true;
                        }
                    }
                    VariantClear(&value);
                    element->Release();
                }
            }

            {
                std::lock_guard lock(mutex_);
                result_password_ = is_password;
                completed_id_ = id;
            }
            cv_caller_.notify_all();
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_worker_;
    std::condition_variable cv_caller_;
    std::uint64_t next_request_ = 0;
    std::uint64_t request_id_ = 0;
    std::uint64_t completed_id_ = 0;
    HWND request_focus_ = nullptr;
    bool result_password_ = false;
};

std::mutex g_cache_mutex;
std::unordered_map<HWND, bool> g_uia_cache;

}  // namespace

void PasswordGuard::warm_up() {
    try {
        static_cast<void>(UiaWorker::instance());
    } catch (...) {
    }
}

void PasswordGuard::invalidate_cache() noexcept {
    try {
        std::lock_guard lock(g_cache_mutex);
        g_uia_cache.clear();
    } catch (...) {
    }
}

bool PasswordGuard::is_structural_password(HWND focus) {
    if (focus == nullptr || !IsWindow(focus)) {
        return false;
    }

    const LONG_PTR style = GetWindowLongPtrW(focus, GWL_STYLE);
    if ((style & ES_PASSWORD) != 0) {
        return true;
    }

    wchar_t class_name[256]{};
    if (GetClassNameW(focus, class_name, 256) > 0) {
        const std::wstring lowered = lower_ascii(class_name);
        if (lowered.find(L"password") != std::wstring::npos ||
            lowered.find(L"passwd") != std::wstring::npos) {
            return true;
        }
    }

    DWORD_PTR password_char = 0;
    const LRESULT sent = SendMessageTimeoutW(
        focus,
        kEmGetPasswordChar,
        0,
        0,
        SMTO_ABORTIFHUNG | SMTO_BLOCK,
        kStructuralTimeoutMs,
        &password_char);
    return sent != 0 && password_char != 0;
}

bool PasswordGuard::is_password_context(HWND foreground, const AppConfig& config) {
    if (!config.ignore_password_fields || foreground == nullptr) {
        return false;
    }
    const HWND focus = WindowContext::focused_control(foreground);
    if (focus == nullptr || !IsWindow(focus)) {
        return false;
    }
    if (is_structural_password(focus)) {
        return true;
    }

    const HWND cache_key = focus;
    {
        std::lock_guard lock(g_cache_mutex);
        const auto it = g_uia_cache.find(cache_key);
        if (it != g_uia_cache.end()) {
            return it->second;
        }
    }

    const UiaWorker::QueryResult result = UiaWorker::instance().query(focus, kUiaTimeoutMs);
    if (!result.completed) {
        // UIA hung or responded too slowly. Better skip conversion than corrupt a password.
        return true;
    }
    try {
        std::lock_guard lock(g_cache_mutex);
        g_uia_cache[cache_key] = result.is_password;
    } catch (...) {
    }
    return result.is_password;
}
