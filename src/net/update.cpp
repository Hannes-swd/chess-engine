#include "net/update.hpp"

#include "util/json.hpp"

#include <algorithm>
#include <cctype>

namespace chess::net {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// "v1.2.3-beta" -> Zahlen {1,2,3}, Zusatz "beta"
void splitVersion(const std::string& v, std::vector<int>& nums, std::string& suffix) {
    size_t i = 0;
    while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i;  // "v" am Anfang
    int cur = 0;
    bool any = false;
    for (; i < v.size(); ++i) {
        const char c = v[i];
        if (std::isdigit(static_cast<unsigned char>(c))) {
            cur = cur * 10 + (c - '0');
            any = true;
        } else if (c == '.') {
            nums.push_back(cur);
            cur = 0;
            any = false;
        } else {
            suffix = v.substr(i + (c == '-' || c == '+' ? 1 : 0));
            break;
        }
    }
    if (any || nums.empty()) nums.push_back(cur);
}

}  // namespace

int compareVersions(const std::string& a, const std::string& b) {
    std::vector<int> na, nb;
    std::string sa, sb;
    splitVersion(a, na, sa);
    splitVersion(b, nb, sb);
    const size_t n = std::max(na.size(), nb.size());
    for (size_t i = 0; i < n; ++i) {
        const int x = i < na.size() ? na[i] : 0, y = i < nb.size() ? nb[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    // Gleiche Zahlen: ohne Zusatz ist neuer als mit ("1.2.0" > "1.2.0-beta")
    if (sa.empty() != sb.empty()) return sa.empty() ? 1 : -1;
    return sa == sb ? 0 : (sa < sb ? -1 : 1);
}

std::optional<Release> parseRelease(const std::string& text, std::string* error) {
    std::string err;
    const auto v = json::parse(text, &err);
    if (!v || !v->isObject()) {
        if (error) *error = err.empty() ? "keine gültige Antwort" : err;
        return std::nullopt;
    }
    Release r;
    r.tag = v->getString("tag_name", "");
    if (r.tag.empty()) {
        if (error) *error = v->getString("message", "kein Release gefunden");
        return std::nullopt;
    }
    r.version = r.tag;
    while (!r.version.empty() && !std::isdigit(static_cast<unsigned char>(r.version.front()))) r.version.erase(0, 1);
    r.name = v->getString("name", r.tag);
    r.notes = v->getString("body", "");
    r.pageUrl = v->getString("html_url", "");
    r.prerelease = v->getBool("prerelease", false);
    if (const json::Value* list = v->find("assets"); list && list->isArray())
        for (const json::Value& a : list->asArray()) {
            if (!a.isObject()) continue;
            ReleaseAsset asset;
            asset.name = a.getString("name", "");
            asset.url = a.getString("browser_download_url", "");
            asset.size = static_cast<long long>(a.getNumber("size", 0));
            if (!asset.name.empty() && asset.url.rfind("https://", 0) == 0) r.assets.push_back(std::move(asset));
        }
    return r;
}

const ReleaseAsset* pickAsset(const Release& r, UpdatePlatform platform) {
    const ReleaseAsset* fallback = nullptr;
    for (const ReleaseAsset& a : r.assets) {
        const std::string n = lower(a.name);
        if (platform == UpdatePlatform::Android) {
            if (endsWith(n, ".apk")) return &a;
        } else if (endsWith(n, ".zip")) {
            if (n.find("win") != std::string::npos) return &a;
            if (!fallback && n.find("android") == std::string::npos && n.find("source") == std::string::npos) fallback = &a;
        }
    }
    return fallback;
}

std::string plainNotes(const std::string& md, size_t maxChars) {
    std::string out;
    size_t i = 0;
    bool lineStart = true;
    while (i < md.size() && out.size() < maxChars) {
        const char c = md[i];
        if (c == '\r') {
            ++i;
            continue;
        }
        if (lineStart) {
            // Ueberschriften "#", Aufzaehlungen "- " / "* " -> "• "
            while (i < md.size() && md[i] == '#') ++i;
            while (i < md.size() && md[i] == ' ' && out.empty()) ++i;
            if (i + 1 < md.size() && (md[i] == '-' || md[i] == '*') && md[i + 1] == ' ') {
                out += "• ";
                i += 2;
            }
            lineStart = false;
            continue;
        }
        if (c == '*' || c == '_' || c == '`') {  // Hervorhebungen weglassen
            ++i;
            continue;
        }
        if (c == '\n') {
            if (!out.empty() && out.back() == '\n' && out.size() >= 2 && out[out.size() - 2] == '\n') {
                ++i;  // hoechstens eine Leerzeile
                lineStart = true;
                continue;
            }
            lineStart = true;
        }
        out += c;
        ++i;
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    if (i < md.size()) out += " …";
    return out;
}

}  // namespace chess::net
