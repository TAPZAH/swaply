#pragma once

#include "config.h"
#include "hook_manager.h"
#include "layout_detector.h"
#include "translator.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

class TextTracker {
public:
    enum class Action {
        None,
        ConvertWord,
        AutoConvert,
        ConvertSelection,
        LearnWord,
        Undo,
        DiscardUndo,
    };

    struct Glyph {
        wchar_t ch = 0;
        UINT vk = 0;
        bool shift = false;
        bool caps = false;
        Translator::Layout layout = Translator::Layout::En;
    };

    static constexpr std::size_t max_word_length = 128;

    explicit TextTracker(AppConfig& config);

    [[nodiscard]] Action on_key(const HookManager::KeyEvent& event);
    void clear() noexcept;
    void assign_converted(std::wstring_view converted, Translator::Layout display_layout);
    // Keeps the converted word plus its trailing delimiter as one unit so the
    // convert hotkey can act on it (toggle) until any other key is pressed.
    void finalize(std::wstring_view converted, UINT terminator, Translator::Layout display_layout);

    [[nodiscard]] std::wstring current_word() const;
    [[nodiscard]] std::wstring converted_word() const;
    [[nodiscard]] Translator::Layout source_layout() const;
    [[nodiscard]] LayoutDetector::WordDecision plan_auto(bool early) const;
    [[nodiscard]] bool should_auto_convert() const;
    [[nodiscard]] UINT terminator() const noexcept { return terminator_; }
    [[nodiscard]] bool empty() const noexcept { return glyphs_.empty(); }
    [[nodiscard]] bool finalized() const noexcept { return finalized_; }
    [[nodiscard]] HWND target_window() const noexcept { return target_window_; }

private:
    [[nodiscard]] bool caps_lock_active() const noexcept;
    bool auto_actions_enabled() const noexcept;

    AppConfig* config_ = nullptr;
    std::vector<Glyph> glyphs_;
    UINT terminator_ = 0;
    HWND target_window_ = nullptr;
    bool finalized_ = false;
    bool auto_switch_allowed_ = true;
};
