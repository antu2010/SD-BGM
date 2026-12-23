#include "bgm_config.h"
#include "bgm_shortcuts.h"

#include <cstdio>
#include <cstring>

#include "vendor/cJSON.h"

namespace bgm {

namespace {

int clampInt(double v, int lo, int hi) {
    if (!(v == v)) return lo; // NaN
    if (v < lo) return lo;
    if (v > hi) return hi;
    return (int)v;
}

bool readFile(const char* path, std::string& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    out.clear();
    char buf[1024];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
        if (out.size() > 64 * 1024) break; // a settings file this large is not ours
    }
    std::fclose(f);
    return true;
}

// Sets (replacing) a key of an object.
void setBool(cJSON* o, const char* k, bool v) {
    cJSON* it = cJSON_CreateBool(v ? 1 : 0);
    if (cJSON_HasObjectItem(o, k)) cJSON_ReplaceItemInObject(o, k, it); else cJSON_AddItemToObject(o, k, it);
}
void setNum(cJSON* o, const char* k, double v) {
    cJSON* it = cJSON_CreateNumber(v);
    if (cJSON_HasObjectItem(o, k)) cJSON_ReplaceItemInObject(o, k, it); else cJSON_AddItemToObject(o, k, it);
}
void setStr(cJSON* o, const char* k, const std::string& v) {
    cJSON* it = cJSON_CreateString(v.c_str());
    if (cJSON_HasObjectItem(o, k)) cJSON_ReplaceItemInObject(o, k, it); else cJSON_AddItemToObject(o, k, it);
}

const char* outputName(Output o) { return o == Output::Tv ? "tv" : (o == Output::GamePad ? "gamepad" : "both"); }
const char* sourceName(Source s) { return s == Source::AllMusic ? "all_music" : "last_session"; }
const char* repeatName(int r) { return r == 1 ? "all" : (r == 2 ? "one" : "off"); }

} // namespace

// "music", "Music/Rock", "/music/" -> the cleaned folder; anything with "..", a drive letter, a backslash or control characters
// (a path that could leave the SD card's music area) becomes the default "music".
std::string cleanMusicFolder(const std::string& in) {
    std::string f;
    for (char c : in) {
        if ((unsigned char)c < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return "music";
        f += c;
    }
    while (!f.empty() && f.front() == '/') f.erase(f.begin());
    while (!f.empty() && f.back() == '/') f.pop_back();
    if (f.empty() || f.size() > 120) return "music";
    size_t i = 0;
    while (i <= f.size()) {                                   // no "." / ".." / empty parts
        size_t j = f.find('/', i);
        if (j == std::string::npos) j = f.size();
        const std::string part = f.substr(i, j - i);
        if (part.empty() || part == "." || part == "..") return "music";
        i = j + 1;
    }
    return f;
}


void sanitize(Settings& s) {
    s.volume = clampInt(s.volume, 0, 100);
    s.duckingVolume = clampInt(s.duckingVolume, 0, 100);
    s.repeat = clampInt(s.repeat, 0, 2);
    shortcuts::sanitizeShortcuts(s);
    s.seekSeconds = clampInt(s.seekSeconds, 5, 60);
    s.notificationParts &= kNotifyAll;
    if (s.notificationParts == 0) s.notificationParts = kNotifyTitle | kNotifyArtist | kNotifyState | kNotifyTime;   // an empty notification is useless
    s.musicFolder = cleanMusicFolder(s.musicFolder);
    std::vector<std::string> ids;                       // keep only well-formed 16-digit hex title ids (lower case)
    for (std::string t : s.ignoreTitles) {
        bool ok = t.size() == 16;
        for (char& c : t) {
            if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
            ok = ok && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
        }
        if (ok && ids.size() < 16) ids.push_back(t);
    }
    s.ignoreTitles = ids;
}

Settings parseSettings(const std::string& json, std::string* note) {
    Settings s;
    if (json.empty()) { if (note) *note = "settings file is empty: using defaults"; return s; }
    cJSON* root = cJSON_Parse(json.c_str());
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        if (note) *note = "settings file is not valid JSON: using defaults";
        return s;
    }
    auto b = [&](const char* k, bool& dst) { const cJSON* v = cJSON_GetObjectItem(root, k); if (cJSON_IsBool(v)) dst = cJSON_IsTrue(v); };
    auto n = [&](const char* k, int& dst) { const cJSON* v = cJSON_GetObjectItem(root, k); if (cJSON_IsNumber(v)) dst = clampInt(v->valuedouble, -1000000, 1000000); };
    auto str = [&](const char* k, std::string& dst) { const cJSON* v = cJSON_GetObjectItem(root, k); if (cJSON_IsString(v) && v->valuestring) dst = v->valuestring; };
    b("enabled", s.enabled);
    n("volume", s.volume);
    b("shuffle", s.shuffle);
    b("startOnGameLaunch", s.startOnGameLaunch);
    b("resumePreviousSession", s.resumePreviousSession);
    b("duckingEnabled", s.duckingEnabled);
    n("duckingVolume", s.duckingVolume);
    b("trackToast", s.trackToast);
    b("shortcuts", s.shortcuts);
    b("statusNotification", s.statusNotification);
    b("shortcutsBlockGame", s.shortcutsBlockGame);
    n("notificationParts", s.notificationParts);
    n("shortcutComboPlayPause", s.shortcutComboPlayPause);
    n("shortcutComboNext", s.shortcutComboNext);
    n("shortcutComboPrevious", s.shortcutComboPrevious);
    n("shortcutComboVolumeUp", s.shortcutComboVolumeUp);
    n("shortcutComboVolumeDown", s.shortcutComboVolumeDown);
    n("shortcutComboSeekBack", s.shortcutComboSeekBack);
    n("shortcutComboSeekForward", s.shortcutComboSeekForward);
    n("shortcutComboFavorite", s.shortcutComboFavorite);
    n("seekSeconds", s.seekSeconds);
    str("musicFolder", s.musicFolder);
    if (const cJSON* v = cJSON_GetObjectItem(root, "ignoreTitles"); cJSON_IsArray(v)) {
        const cJSON* e = nullptr;
        cJSON_ArrayForEach(e, v) if (cJSON_IsString(e) && e->valuestring) s.ignoreTitles.push_back(e->valuestring);
    }
    // "repeat" accepts the documented strings and, leniently, a bool (older drafts) or a number
    if (const cJSON* v = cJSON_GetObjectItem(root, "repeat")) {
        if (cJSON_IsString(v) && v->valuestring) s.repeat = !strcmp(v->valuestring, "all") ? 1 : (!strcmp(v->valuestring, "one") ? 2 : 0);
        else if (cJSON_IsBool(v)) s.repeat = cJSON_IsTrue(v) ? 1 : 0;
        else if (cJSON_IsNumber(v)) s.repeat = (int)v->valuedouble;
    }
    if (const cJSON* v = cJSON_GetObjectItem(root, "outputDevice")) {
        if (cJSON_IsString(v) && v->valuestring) {
            if (!strcmp(v->valuestring, "tv")) s.output = Output::Tv;
            else if (!strcmp(v->valuestring, "gamepad")) s.output = Output::GamePad;
            else s.output = Output::Both;
        }
    }
    if (const cJSON* v = cJSON_GetObjectItem(root, "source")) {
        if (cJSON_IsString(v) && v->valuestring) {
            if (!strcmp(v->valuestring, "all_music")) s.source = Source::AllMusic;
            else s.source = Source::LastSession;
        }
    }
    cJSON_Delete(root);
    sanitize(s);
    return s;
}

Settings loadSettings(const char* path, std::string* note) {
    std::string text;
    if (!readFile(path, text)) { if (note) note->clear(); return Settings(); } // no file yet: the defaults are fine
    return parseSettings(text, note);
}

std::string toJsonText(const Settings& in, const std::string& existingJson) {
    Settings s = in;
    sanitize(s);
    cJSON* root = existingJson.empty() ? nullptr : cJSON_Parse(existingJson.c_str());
    if (!root || !cJSON_IsObject(root)) { if (root) cJSON_Delete(root); root = cJSON_CreateObject(); }
    setBool(root, "enabled", s.enabled);
    setNum(root, "volume", s.volume);
    setBool(root, "shuffle", s.shuffle);
    setStr(root, "repeat", repeatName(s.repeat));
    setBool(root, "startOnGameLaunch", s.startOnGameLaunch);
    setBool(root, "resumePreviousSession", s.resumePreviousSession);
    setBool(root, "duckingEnabled", s.duckingEnabled);
    setNum(root, "duckingVolume", s.duckingVolume);
    setStr(root, "outputDevice", outputName(s.output));
    setBool(root, "trackToast", s.trackToast);
    setBool(root, "shortcuts", s.shortcuts);
    setBool(root, "statusNotification", s.statusNotification);
    setBool(root, "shortcutsBlockGame", s.shortcutsBlockGame);
    setNum(root, "notificationParts", s.notificationParts);
    setNum(root, "shortcutComboPlayPause", s.shortcutComboPlayPause);
    setNum(root, "shortcutComboNext", s.shortcutComboNext);
    setNum(root, "shortcutComboPrevious", s.shortcutComboPrevious);
    setNum(root, "shortcutComboVolumeUp", s.shortcutComboVolumeUp);
    setNum(root, "shortcutComboVolumeDown", s.shortcutComboVolumeDown);
    setNum(root, "shortcutComboSeekBack", s.shortcutComboSeekBack);
    setNum(root, "shortcutComboSeekForward", s.shortcutComboSeekForward);
    setNum(root, "shortcutComboFavorite", s.shortcutComboFavorite);
    setNum(root, "seekSeconds", s.seekSeconds);
    setStr(root, "source", sourceName(s.source));
    setStr(root, "musicFolder", s.musicFolder);
    cJSON* titles = cJSON_CreateArray();
    for (const std::string& t : s.ignoreTitles) cJSON_AddItemToArray(titles, cJSON_CreateString(t.c_str()));
    if (cJSON_HasObjectItem(root, "ignoreTitles")) cJSON_ReplaceItemInObject(root, "ignoreTitles", titles);
    else cJSON_AddItemToObject(root, "ignoreTitles", titles);
    char* printed = cJSON_Print(root);
    std::string out = printed ? printed : "";
    if (printed) cJSON_free(printed);
    cJSON_Delete(root);
    return out;
}

bool saveSettings(const char* path, const Settings& s) {
    std::string existing;
    const bool had = readFile(path, existing);
    if (had) {
        cJSON* probe = cJSON_Parse(existing.c_str());
        const bool valid = probe && cJSON_IsObject(probe);
        if (probe) cJSON_Delete(probe);
        if (!valid && !existing.empty()) {                    // keep the user's broken file instead of overwriting it
            const std::string bad = std::string(path) + ".bad";
            std::remove(bad.c_str());
            std::rename(path, bad.c_str());
            existing.clear();
        }
    }
    const std::string text = toJsonText(s, existing);
    if (text.empty()) return false;
    const std::string tmp = std::string(path) + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    std::fclose(f);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path);
    if (std::rename(tmp.c_str(), path) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

} // namespace bgm
