// bgm_plays.cpp -- see bgm_plays.h.
#include "bgm_plays.h"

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

Plays::Plays(std::string path) : path_(path.empty() ? std::string(kPlaysPath) : std::move(path)) {}
Plays& Plays::instance() { static Plays p; return p; }

void Plays::ensureLoaded() const {
    if (loaded_) return;
    loaded_ = true;
    items_.clear();
    std::string text;
    if (!readAll(path_, text)) return;
    cJSON* root = cJSON_Parse(text.c_str());
    if (!root) return;                                            // damaged: start again from nothing
    const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, "plays");
    if (cJSON_IsArray(arr)) {
        const cJSON* e = nullptr;
        cJSON_ArrayForEach(e, arr) {
            if (!cJSON_IsObject(e) || items_.size() >= kMax) continue;
            picker::Song s;
            s.id = strOf(e, "id");
            const cJSON* c = cJSON_GetObjectItemCaseSensitive(e, "count");
            if (s.id.empty() || !cJSON_IsNumber(c) || c->valuedouble < 1) continue;
            s.playCount = (int)c->valuedouble;
            s.name = strOf(e, "name"); s.artist = strOf(e, "artist"); s.album = strOf(e, "album");
            const cJSON* d = cJSON_GetObjectItemCaseSensitive(e, "durationMs");
            if (cJSON_IsNumber(d)) s.durationMs = (int64_t)d->valuedouble;
            items_.push_back(std::move(s));
        }
    }
    cJSON_Delete(root);
}

bool Plays::save() const {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON* arr = cJSON_AddArrayToObject(root, "plays");
    for (const picker::Song& s : items_) {
        cJSON* e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", s.id.c_str());
        cJSON_AddNumberToObject(e, "count", s.playCount);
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
        const size_t len = std::char_traits<char>::length(text);
        ok = std::fwrite(text, 1, len, f) == len;
        ok = (std::fclose(f) == 0) && ok;
    }
    cJSON_free(text);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path_.c_str());
    if (std::rename(tmp.c_str(), path_.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

void Plays::record(const Track& t) {
    if (t.id.empty()) return;
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    auto it = std::find_if(items_.begin(), items_.end(), [&](const picker::Song& s) { return s.id == t.id; });
    if (it != items_.end()) {
        it->playCount++;
        if (!t.name.empty()) { it->name = t.name; it->artist = t.artist; it->album = t.album; }
        if (t.durationMs > 0) it->durationMs = t.durationMs;
    } else {
        if (items_.size() >= kMax) {                              // full: the least played one makes room
            auto least = std::min_element(items_.begin(), items_.end(), [](const picker::Song& a, const picker::Song& b) { return a.playCount < b.playCount; });
            items_.erase(least);
        }
        picker::Song s;
        s.id = t.id; s.name = t.name; s.artist = t.artist; s.album = t.album; s.durationMs = t.durationMs; s.playCount = 1;
        items_.push_back(std::move(s));
    }
    save();
}

int Plays::count(const std::string& id) const {
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    for (const picker::Song& s : items_) if (s.id == id) return s.playCount;
    return 0;
}

std::vector<picker::Song> Plays::top(size_t n) const {
    std::lock_guard<std::mutex> lock(mu_);
    ensureLoaded();
    std::vector<picker::Song> all = items_;
    return picker::topPlayed(std::move(all), n);
}

} // namespace bgm
