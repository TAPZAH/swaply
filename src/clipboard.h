#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct ClipboardEntry {
    UINT format = 0;
    std::vector<std::uint8_t> bytes;
};

struct ClipboardSnapshot {
    std::vector<ClipboardEntry> entries;
};

class Clipboard {
public:
    // Saves all clipboard formats that can be represented as global memory.
    // Some GDI/private formats are intentionally skipped; this is best-effort.
    [[nodiscard]] static bool save(ClipboardSnapshot& out, unsigned retry_timeout_ms);
    [[nodiscard]] static bool restore(const ClipboardSnapshot& snapshot, unsigned retry_timeout_ms);

    [[nodiscard]] static bool read_unicode_text(std::wstring& out, unsigned retry_timeout_ms);
    [[nodiscard]] static bool set_unicode_text(std::wstring_view text, unsigned retry_timeout_ms);
    [[nodiscard]] static bool wait_for_unicode_text(
        DWORD previous_sequence,
        unsigned timeout_ms,
        std::wstring& out);
};
