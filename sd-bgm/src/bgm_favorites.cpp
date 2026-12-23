// bgm_favorites.cpp -- see bgm_favorites.h.
#include "bgm_favorites.h"

#include <algorithm>
#include <cstdio>

#include "bgm_paths.h"
#include "vendor/cJSON.h"

namespace bgm {

namespace {

bool readAll(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
std::string strOf(const cJSON* o, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
} // namespace

Favorites::Favorites(std::string path) : path_(path.empty() ? std::string(kFavoritesPath) : std::move(path)) {}

Favorites& Favorites::instance() { static Favorites f; return f; }

void Favorites::ensureLoaded() const {
    if (loaded_) return;
    loaded_ = true;
    items_.clear();
    std::string text;
    if (!readAll(path_, text)) return;                          // no file yet: no favourites
    cJSON* root = cJSON_Parse(text.c_str());
    if (!root) return;                                          // damaged: start empty (the next save replaces it)
    const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, "favorites");
    if (cJSON_IsArray(arr)) {
        const cJSON* e = nullptr;
        cJSON_ArrayForEach(e, arr) {
            if (!cJSON_IsObject(e) || items_.size() >= kMax) continue;
            picker::Song s;
            s.id = strOf(e, "id");
            if (s.id.empty()) continue;
            s.name = strOf(e, "name"); s.artist = strOf(e, "artist"); s.album = strOf(e, "album");
            const cJSON* rt = cJSON_GetObjectItemCaseSensitive(e, "durationMs");
            if (cJSON_IsNumber(rt)) s.durationMs = (int64_t)rt->valuedouble;
            bool dup = false;
            for (const picker::Song& o : items_) if (o.id == s.id) dup = true;
            if (!dup) items_.push_back(std::move(s));
        }
    }
    cJSON_Delete(root);
}

bool Favorites::save() const {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON* arr = cJSON_AddArrayToObject(root, "favorites");
    for (const picker::Song& s : items_) {
        cJSON* e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", s.id.c_str());
        cJSON_AddStringToObject(e, "name", s.name.c_str());
        cJSON_AddStringToObject(e, "artist", s.artist.c_str());
        cJSON_AddStringToObject(e, "album", s.album.c_str());
        cJSON_AddNumberToObject(e, "durationMs", (double)s.durationMs);
        cJSON_AddItemToArray(arr, e);
    }
    char* text = cJSON_Print(root);
    cJSON_Delete(root);
    if (!text) return false;
    const std::string tmp = path_ + ".tmp";
    bool ok = false;
    if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
        ok = std::fwrite(text, 1, std::char_traits<char>::length(text), f) == std::char_traits<char>::length(text);
        ok = (std::fclose(f) == 0) && ok;
    }
    cJSON_free(text);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path_.c_str());                                 // rename() onto an existing file is not guaranteed on every FAT layer
    if (std::rename(tmp.c_str(), path_.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

std::vector<picker::Song> Favorites::list() const {
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    return std::vector<picker::Song>(items_.rbegin(), items_.rend());
}
size_t Favorites::count() const { std::lock_guard<std::mutex> lock(mu_); ensureLoaded(); return items_.size(); }
bool Favorites::contains(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    for (const picker::Song& s : items_) if (s.id == id) return true;
    return false;
}
uint32_t Favorites::version() const { std::lock_guard<std::mutex> lock(mu_); return version_; }

bool Favorites::add(const picker::Song& s) {
    if (s.id.empty()) return false;
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    for (const picker::Song& o : items_) if (o.id == s.id) return true;
    picker::Song c = s;
    c.playCount = 0; c.index = -1; c.disc = -1;
    items_.push_back(std::move(c));
    if (items_.size() > kMax) items_.erase(items_.begin());     // the oldest one makes room
    version_++;
    save();
    return true;
}

bool Favorites::remove(const std::string& id) {
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    const size_t before = items_.size();
    items_.erase(std::remove_if(items_.begin(), items_.end(), [&](const picker::Song& s) { return s.id == id; }), items_.end());
    if (items_.size() == before) return false;
    version_++;
    save();
    return true;
}

bool Favorites::toggle(const picker::Song& s) {
    if (contains(s.id)) { remove(s.id); return false; }
    return add(s);
}

} // namespace bgm
