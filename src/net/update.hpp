#pragma once

// Updates ueber GitHub-Releases: Antwort von
//   https://api.github.com/repos/<owner>/<repo>/releases/latest
// lesen, Versionsnummern vergleichen und die passende Datei (Windows-ZIP oder Android-APK) waehlen.
// Hier steht nur die Logik ohne Netzwerk – das Herunterladen macht die App (HTTPS je Plattform).

#include <optional>
#include <string>
#include <vector>

namespace chess::net {

inline constexpr const char* kUpdateRepo = "Hannes-swd/chess-engine";
inline constexpr const char* kUpdateApi = "https://api.github.com/repos/Hannes-swd/chess-engine/releases/latest";

struct ReleaseAsset {
    std::string name, url;  // url = browser_download_url
    long long size = 0;
};

struct Release {
    std::string tag;      // "v1.2.0"
    std::string version;  // "1.2.0"
    std::string name;     // Titel des Releases
    std::string notes;    // Beschreibung (Markdown)
    std::string pageUrl;  // html_url
    bool prerelease = false;
    std::vector<ReleaseAsset> assets;
};

enum class UpdatePlatform { Windows, Android };

std::optional<Release> parseRelease(const std::string& json, std::string* error = nullptr);
// <0: a aelter als b, 0: gleich, >0: a neuer. "v1.2" == "1.2.0"; Zusaetze wie "-beta" zaehlen als aelter.
int compareVersions(const std::string& a, const std::string& b);
// Windows: ZIP mit "win" im Namen (sonst irgendein ZIP); Android: APK. nullptr = keine passende Datei.
const ReleaseAsset* pickAsset(const Release& r, UpdatePlatform platform);
// Release-Notizen kuerzen und von einfachem Markdown befreien (fuer die Anzeige in der App)
std::string plainNotes(const std::string& markdown, size_t maxChars);

}  // namespace chess::net
