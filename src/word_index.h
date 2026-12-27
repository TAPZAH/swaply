#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

class WordIndex {
public:
    void add(std::wstring word);
    void finalize();
    bool load_utf8_file(const std::wstring& path);

    [[nodiscard]] bool contains(std::wstring_view word) const;
    // Exact spelling check that keeps ё distinct from е (case-insensitive).
    [[nodiscard]] bool contains_exact(std::wstring_view word) const;
    // 1-based position in the frequency list (smaller = more frequent), or 0
    // when the word did not come from the loaded frequency list.
    [[nodiscard]] int rank_of(std::wstring_view word) const;
    [[nodiscard]] bool has_prefix(std::wstring_view prefix) const;

private:
    std::vector<std::wstring> words_;
    std::vector<std::wstring> exact_words_;
    std::vector<std::pair<std::wstring, int>> ranked_words_;
};
