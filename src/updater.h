#pragma once

#include <Windows.h>

#include <string>
#include <string_view>

struct UpdateInfo {
    bool available = false;
    bool check_failed = false;
    std::wstring version;
    std::wstring url;
    std::wstring notes;
};

class Updater {
public:
    // Synchronous HTTPS request to the GitHub releases API. Reports whether a
    // newer release exists and where its setup executable can be downloaded.
    [[nodiscard]] static UpdateInfo check();

    // Parses a GitHub releases JSON response and selects the newest published
    // release (including beta/RC pre-releases) newer than current_version that
    // has a setup asset. Returns false only when the response is malformed.
    [[nodiscard]] static bool parse_releases(
        std::string_view body,
        std::wstring_view current_version,
        UpdateInfo& info);

    // Semantic-ish version comparison used by the updater. Understands normal
    // versions and beta/RC suffixes, e.g. 1.0RC2 > 1.0RC > 0.994 beta > 0.993 beta
    // and 1.0 > 1.0RC.
    [[nodiscard]] static bool is_newer_version(
        std::wstring_view candidate,
        std::wstring_view current);

    // Downloads the setup executable to a temporary file and launches it.
    // The installer runs silently, closes Swaply and relaunches the new version.
    // Returns true when the installer was started.
    static bool download_and_run(const std::wstring& url);
};
