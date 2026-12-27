#include "triggers.h"

#include "utf8.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <vector>

namespace {

std::unordered_set<std::wstring> g_en_keys;
std::unordered_set<std::wstring> g_ru_keys;

[[nodiscard]] wchar_t fold_char(wchar_t ch) noexcept {
    if (ch >= L'A' && ch <= L'Z') {
        return static_cast<wchar_t>(ch - L'A' + L'a');
    }
    if (ch >= L'А' && ch <= L'Я') {
        return static_cast<wchar_t>(ch - L'А' + L'а');
    }
    if (ch == L'Ё' || ch == L'ё') {
        return L'е';
    }
    return ch;
}

[[nodiscard]] std::wstring fold_text(std::wstring_view text) {
    std::wstring folded;
    folded.reserve(text.size());
    for (const wchar_t ch : text) {
        folded.push_back(fold_char(ch));
    }
    return folded;
}

[[nodiscard]] std::unordered_set<std::wstring>& set_for(Translator::Layout layout) {
    return layout == Translator::Layout::Ru ? g_ru_keys : g_en_keys;
}

[[nodiscard]] bool read_trigger_file(const std::wstring& path, std::vector<std::wstring>& out) {
#ifdef _WIN32
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
#else
    std::ifstream file(wide_to_utf8(path), std::ios::binary);
#endif
    if (!file) {
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size < 0 || size > 8 * 1024 * 1024) {
        return false;
    }
    file.seekg(0, std::ios::beg);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (size > 0 && !file.read(bytes.data(), size)) {
        return false;
    }
    std::size_t pos = 0;
    while (pos <= bytes.size()) {
        const std::size_t end = bytes.find('\n', pos);
        std::string_view line =
            end == std::string::npos ? std::string_view(bytes).substr(pos)
                                     : std::string_view(bytes).substr(pos, end - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            line.remove_prefix(1);
        }
        if (!line.empty() && line.front() != '#') {
            std::wstring wide = utf8_to_wide(line);
            if (!wide.empty()) {
                out.push_back(std::move(wide));
            }
        }
        if (end == std::string::npos) {
            break;
        }
        pos = end + 1;
    }
    return true;
}

}  // namespace

void Triggers::clear() noexcept {
    g_en_keys.clear();
    g_ru_keys.clear();
}

void Triggers::set(std::vector<std::wstring> values, Translator::Layout source_layout) {
    auto& target = set_for(source_layout);
    target.clear();
    for (auto& value : values) {
        const std::wstring folded = fold_text(value);
        if (!folded.empty()) {
            target.insert(std::move(folded));
        }
    }
}

bool Triggers::load_file(const std::wstring& path, Translator::Layout source_layout) {
    std::vector<std::wstring> values;
    if (!read_trigger_file(path, values)) {
        set({}, source_layout);
        return false;
    }
    set(std::move(values), source_layout);
    return true;
}

bool Triggers::has(std::wstring_view typed, Translator::Layout source_layout) {
    if (typed.empty() || source_layout == Translator::Layout::Other) {
        return false;
    }
    const auto& target = set_for(source_layout);
    return target.find(fold_text(typed)) != target.end();
}

std::size_t Triggers::size(Translator::Layout source_layout) noexcept {
    return set_for(source_layout).size();
}
