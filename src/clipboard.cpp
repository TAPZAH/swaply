#include "clipboard.h"

#include "message_pump.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace {

constexpr std::size_t kMaxClipboardBytes = 16 * 1024 * 1024;
constexpr std::size_t kMaxClipboardTextChars = 2 * 1024 * 1024;

[[nodiscard]] bool is_hglobal_format(UINT format) noexcept {
    switch (format) {
    case CF_BITMAP:
    case CF_METAFILEPICT:
    case CF_PALETTE:
    case CF_ENHMETAFILE:
    case CF_OWNERDISPLAY:
    case CF_DSPBITMAP:
    case CF_DSPMETAFILEPICT:
    case CF_DSPENHMETAFILE:
        return false;
    default:
        break;
    }
    // Private and GDI object ranges are process-owned handles, not global memory.
    if ((format >= CF_PRIVATEFIRST && format <= CF_PRIVATELAST) ||
        (format >= CF_GDIOBJFIRST && format <= CF_GDIOBJLAST)) {
        return false;
    }
    return true;
}

[[nodiscard]] bool open_with_retry(unsigned timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
        if (OpenClipboard(nullptr)) {
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        Sleep(5);
    }
}

[[nodiscard]] bool save_locked(ClipboardSnapshot& out) {
    out.entries.clear();
    UINT format = 0;
    while ((format = EnumClipboardFormats(format)) != 0) {
        if (!is_hglobal_format(format)) {
            continue;
        }
        HANDLE handle = GetClipboardData(format);
        if (handle == nullptr) {
            continue;
        }
        const SIZE_T size = GlobalSize(handle);
        if (size == 0 || size > kMaxClipboardBytes) {
            continue;
        }
        const void* data = GlobalLock(handle);
        if (data == nullptr) {
            continue;
        }
        ClipboardEntry entry;
        entry.format = format;
        entry.bytes.resize(size);
        std::copy_n(static_cast<const std::uint8_t*>(data), size, entry.bytes.begin());
        GlobalUnlock(handle);
        out.entries.push_back(std::move(entry));
    }
    return true;
}

[[nodiscard]] bool write_snapshot_locked(const ClipboardSnapshot& snapshot) {
    if (EmptyClipboard() == FALSE) {
        return false;
    }
    for (const auto& entry : snapshot.entries) {
        if (entry.bytes.empty()) {
            continue;
        }
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, entry.bytes.size());
        if (memory == nullptr) {
            continue;
        }
        void* destination = GlobalLock(memory);
        if (destination == nullptr) {
            GlobalFree(memory);
            continue;
        }
        std::copy_n(entry.bytes.begin(), entry.bytes.size(), static_cast<std::uint8_t*>(destination));
        GlobalUnlock(memory);
        if (SetClipboardData(entry.format, memory) == nullptr) {
            GlobalFree(memory);
        }
    }
    return true;
}

[[nodiscard]] bool read_unicode_locked(std::wstring& out) {
    out.clear();
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return false;
    }
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (handle == nullptr) {
        return false;
    }
    const SIZE_T bytes = GlobalSize(handle);
    if (bytes < sizeof(wchar_t) || bytes > kMaxClipboardTextChars * sizeof(wchar_t)) {
        return false;
    }
    const wchar_t* data = static_cast<const wchar_t*>(GlobalLock(handle));
    if (data == nullptr) {
        return false;
    }
    const std::size_t count =
        std::min(bytes / sizeof(wchar_t), static_cast<std::size_t>(kMaxClipboardTextChars));
    std::size_t length = 0;
    while (length < count && data[length] != L'\0') {
        ++length;
    }
    out.assign(data, length);
    GlobalUnlock(handle);
    return true;
}

}  // namespace

bool Clipboard::save(ClipboardSnapshot& out, unsigned retry_timeout_ms) {
    out.entries.clear();
    if (!open_with_retry(retry_timeout_ms)) {
        return false;
    }
    const bool ok = save_locked(out);
    CloseClipboard();
    return ok;
}

bool Clipboard::restore(const ClipboardSnapshot& snapshot, unsigned retry_timeout_ms) {
    if (!open_with_retry(retry_timeout_ms)) {
        return false;
    }
    const bool ok = write_snapshot_locked(snapshot);
    CloseClipboard();
    return ok;
}

bool Clipboard::read_unicode_text(std::wstring& out, unsigned retry_timeout_ms) {
    out.clear();
    if (!open_with_retry(retry_timeout_ms)) {
        return false;
    }
    const bool ok = read_unicode_locked(out);
    CloseClipboard();
    return ok;
}

bool Clipboard::set_unicode_text(std::wstring_view text, unsigned retry_timeout_ms) {
    if (!open_with_retry(retry_timeout_ms)) {
        return false;
    }
    if (EmptyClipboard() == FALSE) {
        CloseClipboard();
        return false;
    }
    const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        CloseClipboard();
        return false;
    }
    wchar_t* destination = static_cast<wchar_t*>(GlobalLock(memory));
    if (destination == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    if (!text.empty()) {
        std::copy_n(text.data(), text.size(), destination);
    }
    destination[text.size()] = L'\0';
    GlobalUnlock(memory);
    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool Clipboard::wait_for_unicode_text(
    DWORD previous_sequence,
    unsigned timeout_ms,
    std::wstring& out) {
    out.clear();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
        pump_thread_messages();
        if (GetClipboardSequenceNumber() != previous_sequence) {
            std::wstring candidate;
            if (read_unicode_text(candidate, 20)) {
                if (!candidate.empty()) {
                    out = std::move(candidate);
                    return true;
                }
                return false;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        Sleep(10);
    }
}
