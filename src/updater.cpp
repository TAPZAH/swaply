#include "updater.h"

#include "json.h"
#include "version.h"

#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>

namespace {

// Only the official repository is ever contacted, over HTTPS. Binaries are not
// code-signed, so integrity relies on TLS plus this fixed host.
constexpr wchar_t kApiHost[] = L"api.github.com";
constexpr wchar_t kApiPath[] = L"/repos/TAPZAH/swaply/releases?per_page=30";
constexpr std::string_view kDownloadPrefix = "https://github.com/TAPZAH/swaply/";
constexpr std::size_t kMaxResponseBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaxDownloadBytes = 64 * 1024 * 1024;

class WinHttpHandle {
public:
    explicit WinHttpHandle(HINTERNET handle) : handle_(handle) {}
    ~WinHttpHandle() {
        if (handle_ != nullptr) {
            WinHttpCloseHandle(handle_);
        }
    }

    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;

    [[nodiscard]] HINTERNET get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

private:
    HINTERNET handle_ = nullptr;
};

[[nodiscard]] std::wstring utf8_to_wide(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), needed);
    return wide;
}

[[nodiscard]] bool http_get(
    const std::wstring& host,
    const std::wstring& path,
    std::size_t max_bytes,
    std::string& out) {
    WinHttpHandle session(WinHttpOpen(
        L"Swaply-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        return false;
    }
    WinHttpSetTimeouts(session.get(), 5000, 5000, 5000, 5000);

    WinHttpHandle connect(WinHttpConnect(session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connect) {
        return false;
    }

    WinHttpHandle request(WinHttpOpenRequest(
        connect.get(),
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!request) {
        return false;
    }

    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    const wchar_t headers[] =
        L"User-Agent: Swaply-updater\r\n"
        L"Accept: application/vnd.github+json\r\n";
    if (!WinHttpSendRequest(
            request.get(), headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        return false;
    }

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (!WinHttpQueryHeaders(
            request.get(),
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status,
            &status_size,
            WINHTTP_NO_HEADER_INDEX) ||
        status != 200) {
        return false;
    }

    out.clear();
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &available)) {
            return false;
        }
        if (available == 0) {
            break;
        }
        if (available > max_bytes || out.size() > max_bytes - available) {
            return false;
        }

        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), chunk.data(), available, &read)) {
            return false;
        }
        out.append(chunk.data(), read);
    }
    return true;
}

struct ParsedVersion {
    std::array<int, 4> core{0, 0, 0, 0};
    // 1 = alpha/dev, 2 = beta, 3 = RC, 4 = final release.
    int stage = 4;
    int stage_number = 0;
};

[[nodiscard]] int stage_for_token(const std::wstring& token) noexcept {
    if (token == L"rc" || token == L"candidate") {
        return 3;
    }
    if (token == L"beta" || token == L"b") {
        return 2;
    }
    if (token == L"alpha" || token == L"a" || token == L"pre" || token == L"preview" ||
        token == L"dev") {
        return 1;
    }
    if (token == L"stable" || token == L"final" || token == L"release") {
        return 4;
    }
    return 0;  // unknown suffix token
}

[[nodiscard]] ParsedVersion parse_version(std::wstring_view text) {
    ParsedVersion parsed;
    std::size_t pos = 0;
    while (pos < text.size() && (text[pos] == L' ' || text[pos] == L'\t')) {
        ++pos;
    }
    if (pos < text.size() && (text[pos] == L'v' || text[pos] == L'V')) {
        ++pos;
    }

    int component = 0;
    bool any_number = false;
    while (pos < text.size() && component < 4) {
        if (text[pos] < L'0' || text[pos] > L'9') {
            break;
        }
        int value = 0;
        while (pos < text.size() && text[pos] >= L'0' && text[pos] <= L'9') {
            value = value * 10 + static_cast<int>(text[pos] - L'0');
            if (value > 1000000) {
                value = 1000000;
            }
            ++pos;
        }
        parsed.core[static_cast<std::size_t>(component)] = value;
        ++component;
        any_number = true;
        if (pos < text.size() && text[pos] == L'.') {
            ++pos;
            continue;
        }
        break;
    }
    if (!any_number) {
        return parsed;
    }

    std::vector<std::wstring> letter_tokens;
    bool has_suffix_letters = false;
    bool unknown_letters = false;
    int suffix_number = 0;
    bool has_number = false;
    while (pos < text.size()) {
        const wchar_t ch = text[pos];
        if (std::iswdigit(ch)) {
            if (!has_number) {
                int value = 0;
                while (pos < text.size() && std::iswdigit(text[pos])) {
                    value = value * 10 + static_cast<int>(text[pos] - L'0');
                    if (value > 1000000) {
                        value = 1000000;
                    }
                    ++pos;
                }
                suffix_number = value;
                has_number = true;
                continue;
            }
            while (pos < text.size() && std::iswdigit(text[pos])) {
                ++pos;
            }
            continue;
        }
        if (std::iswalpha(ch)) {
            std::wstring token;
            while (pos < text.size() && std::iswalpha(text[pos])) {
                token.push_back(static_cast<wchar_t>(std::towlower(text[pos])));
                ++pos;
            }
            has_suffix_letters = true;
            if (stage_for_token(token) == 0) {
                unknown_letters = true;
            } else {
                letter_tokens.push_back(std::move(token));
            }
            continue;
        }
        ++pos;
    }

    if (has_suffix_letters) {
        int stage = 4;
        bool has_stage_letter = false;
        for (const auto& token : letter_tokens) {
            const int token_stage = stage_for_token(token);
            if (token_stage > 0 && token_stage < 4) {
                if (!has_stage_letter || token_stage > stage) {
                    stage = token_stage;
                    has_stage_letter = true;
                }
            }
        }
        if (!has_stage_letter) {
            if (unknown_letters) {
                // Unknown suffixes (nightly/custom/etc.) are treated as pre-release
                // rather than as a final release.
                stage = 2;
            } else {
                stage = 4;
            }
        }
        parsed.stage = stage;
        parsed.stage_number = has_number ? suffix_number : 0;
    }
    return parsed;
}

[[nodiscard]] int compare_versions(const ParsedVersion& left, const ParsedVersion& right) noexcept {
    for (std::size_t i = 0; i < left.core.size(); ++i) {
        if (left.core[i] != right.core[i]) {
            return left.core[i] < right.core[i] ? -1 : 1;
        }
    }
    if (left.stage != right.stage) {
        return left.stage < right.stage ? -1 : 1;
    }
    if (left.stage_number != right.stage_number) {
        return left.stage_number < right.stage_number ? -1 : 1;
    }
    return 0;
}

[[nodiscard]] bool ends_with(std::string_view text, std::string_view suffix) noexcept {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

[[nodiscard]] bool starts_with(std::string_view text, std::string_view prefix) noexcept {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

[[nodiscard]] bool release_setup_url(const JsonValue& release, std::string& url) {
    const JsonValue* assets = release.find("assets");
    if (assets == nullptr || !assets->is_array()) {
        return false;
    }
    for (const JsonValue& asset : assets->as_array()) {
        if (!asset.is_object()) {
            continue;
        }
        const JsonValue* name = asset.find("name");
        const JsonValue* download = asset.find("browser_download_url");
        if (name == nullptr || !name->is_string() || download == nullptr || !download->is_string()) {
            continue;
        }
        const std::string& download_url = download->as_string();
        if (ends_with(name->as_string(), "-setup.exe") &&
            starts_with(download_url, kDownloadPrefix)) {
            url = download_url;
            return true;
        }
    }
    return false;
}

}  // namespace

bool Updater::is_newer_version(std::wstring_view candidate, std::wstring_view current) {
    return compare_versions(parse_version(candidate), parse_version(current)) > 0;
}

bool Updater::parse_releases(
    std::string_view body,
    std::wstring_view current_version,
    UpdateInfo& info) {
    info = UpdateInfo{};

    JsonValue root;
    std::string error;
    if (!JsonValue::parse(body, root, error) || !root.is_array()) {
        return false;
    }

    bool found = false;
    UpdateInfo best;
    for (const JsonValue& release : root.as_array()) {
        if (!release.is_object()) {
            continue;
        }
        const JsonValue* draft = release.find("draft");
        if (draft != nullptr && draft->as_bool(false)) {
            continue;
        }
        const JsonValue* tag = release.find("tag_name");
        if (tag == nullptr || !tag->is_string() || tag->as_string().empty()) {
            continue;
        }
        const std::wstring tag_wide = utf8_to_wide(tag->as_string());
        if (!is_newer_version(tag_wide, current_version)) {
            continue;
        }
        std::string url;
        if (!release_setup_url(release, url)) {
            continue;
        }

        if (!found || is_newer_version(tag_wide, best.version)) {
            best.available = true;
            best.version = tag_wide;
            best.url = utf8_to_wide(url);
            const JsonValue* release_body = release.find("body");
            if (release_body != nullptr && release_body->is_string()) {
                best.notes = utf8_to_wide(release_body->as_string());
            } else {
                best.notes.clear();
            }
            found = true;
        }
    }

    if (found) {
        info = std::move(best);
    }
    return true;
}

UpdateInfo Updater::check() {
    UpdateInfo info;

    std::string body;
    if (!http_get(kApiHost, kApiPath, kMaxResponseBytes, body)) {
        info.check_failed = true;
        return info;
    }

    if (!parse_releases(body, SWAPLY_VERSION_STRW, info)) {
        info = UpdateInfo{};
        info.check_failed = true;
    }
    return info;
}

bool Updater::download_and_run(const std::wstring& url) {
    if (url.rfind(L"https://github.com/TAPZAH/swaply/", 0) != 0) {
        return false;
    }

    constexpr std::wstring_view scheme = L"https://";
    const auto slash = url.find(L'/', scheme.size());
    if (slash == std::wstring::npos) {
        return false;
    }
    const std::wstring host = url.substr(scheme.size(), slash - scheme.size());
    const std::wstring path = url.substr(slash);

    std::string data;
    if (!http_get(host, path, kMaxDownloadBytes, data) || data.empty()) {
        return false;
    }

    wchar_t temp_dir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, temp_dir) == 0) {
        return false;
    }
    const std::wstring file = std::wstring(temp_dir) + L"Swaply-update-setup.exe";

    HANDLE handle = CreateFileW(
        file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    const bool written_ok =
        data.size() <= MAXDWORD &&
        WriteFile(handle, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) != FALSE &&
        written == data.size();
    CloseHandle(handle);
    if (!written_ok) {
        DeleteFileW(file.c_str());
        return false;
    }

    // NSIS installers support /S. The installer also recognises the temporary
    // Swaply-update-setup.exe filename, so installers launched by older Swaply
    // versions (which passed no arguments) still update silently and relaunch.
    const HINSTANCE result = ShellExecuteW(
        nullptr, L"open", file.c_str(), L"/S", nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        DeleteFileW(file.c_str());
        return false;
    }
    return true;
}
