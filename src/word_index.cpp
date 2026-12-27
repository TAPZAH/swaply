#include "word_index.h"

#include "utf8.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <utility>

#ifdef _WIN32
#include <Windows.h>
#endif

void WordIndex::add(std::wstring word) {
    if (!word.empty()) {
        words_.push_back(std::move(word));
    }
}

void WordIndex::finalize() {
    if (!words_.empty()) {
        std::sort(words_.begin(), words_.end());
        words_.erase(std::unique(words_.begin(), words_.end()), words_.end());
    }
    if (!exact_words_.empty()) {
        std::sort(exact_words_.begin(), exact_words_.end());
        exact_words_.erase(std::unique(exact_words_.begin(), exact_words_.end()), exact_words_.end());
    }
    if (!ranked_words_.empty()) {
        std::sort(ranked_words_.begin(), ranked_words_.end());
    }
}

bool WordIndex::load_utf8_file(const std::wstring& path) {
    std::string text;

#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(file);
        return false;
    }

    text.resize(static_cast<std::size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) {
        return false;
    }
    text.resize(read);
#else
    std::ifstream input(wide_to_utf8(path), std::ios::binary);
    if (!input) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    if (text.size() > 8 * 1024 * 1024) {
        return false;
    }
#endif

    std::string current;
    int frequency_rank = 0;
    const auto flush = [&]() {
        if (current.empty()) {
            return;
        }
        const std::wstring wide = utf8_to_wide(current);
        std::wstring core;
        std::wstring exact;
        core.reserve(wide.size());
        exact.reserve(wide.size());
        for (wchar_t ch : wide) {
            if (ch >= L'A' && ch <= L'Z') {
                ch = static_cast<wchar_t>(ch - L'A' + L'a');
            } else if (ch >= L'А' && ch <= L'Я') {
                ch = static_cast<wchar_t>(ch - L'А' + L'а');
            } else if (ch == L'Ё') {
                ch = L'ё';
            }
            const bool latin = (ch >= L'a' && ch <= L'z');
            const bool cyrillic = (ch >= L'а' && ch <= L'я') || ch == L'ё';
            if (!latin && !cyrillic) {
                continue;
            }
            exact.push_back(ch);
            // Frequency lists carry lots of noise made of one/two letters
            // ("lf", "vs", "ab", ...). Those junk entries make short Latin
            // strings look like known words and block conversions. Real short
            // words live in the curated short lists, so ignore them here.
            const wchar_t folded = (ch == L'ё') ? L'е' : ch;
            if (latin || (folded >= L'а' && folded <= L'я')) {
                core.push_back(folded);
            }
        }
        if (core.size() >= 3) {
            ranked_words_.emplace_back(core, ++frequency_rank);
            add(std::move(core));
            if (exact.size() >= 2) {
                exact_words_.push_back(std::move(exact));
            }
        }
        current.clear();
    };

    for (const char ch : text) {
        if (ch == '\n' || ch == '\r') {
            flush();
        } else {
            current.push_back(ch);
        }
    }
    flush();
    return true;
}

bool WordIndex::contains(std::wstring_view word) const {
    const std::wstring key(word);
    return std::binary_search(words_.begin(), words_.end(), key);
}

bool WordIndex::contains_exact(std::wstring_view word) const {
    std::wstring key;
    key.reserve(word.size());
    for (wchar_t ch : word) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<wchar_t>(ch - L'A' + L'a');
        } else if (ch >= L'А' && ch <= L'Я') {
            ch = static_cast<wchar_t>(ch - L'А' + L'а');
        } else if (ch == L'Ё') {
            ch = L'ё';
        }
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'а' && ch <= L'я') || ch == L'ё') {
            key.push_back(ch);
        }
    }
    return !key.empty() && std::binary_search(exact_words_.begin(), exact_words_.end(), key);
}

int WordIndex::rank_of(std::wstring_view word) const {
    const std::wstring key(word);
    const auto it = std::lower_bound(
        ranked_words_.begin(), ranked_words_.end(), key,
        [](const std::pair<std::wstring, int>& item, const std::wstring& value) {
            return item.first < value;
        });
    if (it == ranked_words_.end() || it->first != key) {
        return 0;
    }
    return it->second;
}

bool WordIndex::has_prefix(std::wstring_view prefix) const {
    if (prefix.empty()) {
        return false;
    }

    const std::wstring key(prefix);
    const auto it = std::lower_bound(words_.begin(), words_.end(), key);
    return it != words_.end() && it->compare(0, key.size(), key) == 0;
}
