#pragma once

#include "translator.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

class Triggers {
public:
    static void clear() noexcept;
    static bool load_file(const std::wstring& path, Translator::Layout source_layout);
    static void set(std::vector<std::wstring> values, Translator::Layout source_layout);

    [[nodiscard]] static bool has(std::wstring_view typed, Translator::Layout source_layout);
    [[nodiscard]] static std::size_t size(Translator::Layout source_layout) noexcept;
};
