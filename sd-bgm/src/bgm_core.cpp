#include "bgm_core.h"

#include <algorithm>
#include <cstdio>

#include "vendor/cJSON.h"

namespace bgm {

namespace { constexpr size_t kMaxSessionTracks = 400; }   // a saved session never holds more songs than this

StartKind chooseStart(const Settings& settings, bool haveOwnSession) {
    if (settings.source == Source::LastSession && settings.resumePreviousSession && haveOwnSession) return StartKind::OwnSession;
    return StartKind::AllMusic;
}

std::unique_ptr<PlayQueue> buildQueue(std::vector<Track> items, int index, const Settings& settings, uint32_t seed) {
    // taken by value and filtered in place: a list the caller moves in is never copied
    items.erase(std::remove_if(items.begin(), items.end(), [](const Track& t) { return t.id.empty(); }), items.end());
    if (items.empty()) return nullptr;
    const size_t start = (index >= 0 && (size_t)index < items.size()) ? (size_t)index : 0;
    std::unique_ptr<PlayQueue> q(new PlayQueue(std::move(items), start, settings.shuffle, seed));
    q->setRepeat((PlayQueue::Repeat)settings.repeat);
    return q;
}

Session windowSession(const PlayQueue& q, const std::string& audibleId, size_t keep) {
    Session s;
    if (q.empty() || keep == 0) return s;
    const size_t cur = q.position();
    size_t audible = cur;
    if (!audibleId.empty())
        for (size_t back = 0; back <= 3 && back <= cur; back++)
            if (q.at(cur - back).id == audibleId) { audible = cur - back; break; }
    const size_t from = q.size() > keep && audible > 20 ? audible - 20 : 0;      // a window around the audible song
    for (size_t i = from; i < q.size() && s.tracks.size() < keep; i++) s.tracks.push_back(q.at(i));
    s.index = (int)(audible - from);
    return s;
}

// ---- the saved session ----
bool loadSession(const std::string& path, Session& out) {
    out = Session();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string text;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
    std::fclose(f);
    cJSON* root = cJSON_Parse(text.c_str());
    if (!root) return false;
    auto str = [](const cJSON* o, const char* k) { const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) && v->valuestring ? std::string(v->valuestring) : std::string(); };
    const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, "tracks");
    if (cJSON_IsArray(arr)) {
        const cJSON* e = nullptr;
        cJSON_ArrayForEach(e, arr) {
            if (!cJSON_IsObject(e) || out.tracks.size() >= kMaxSessionTracks) continue;
            Track t;
            t.id = str(e, "id");
            if (t.id.empty()) continue;
            t.name = str(e, "name"); t.artist = str(e, "artist"); t.album = str(e, "album");
            const cJSON* d = cJSON_GetObjectItemCaseSensitive(e, "durationMs");
            if (cJSON_IsNumber(d) && d->valuedouble > 0) t.durationMs = (int64_t)d->valuedouble;
            out.tracks.push_back(std::move(t));
        }
    }
    const cJSON* idx = cJSON_GetObjectItemCaseSensitive(root, "index");
    const cJSON* pos = cJSON_GetObjectItemCaseSensitive(root, "positionMs");
    if (cJSON_IsNumber(idx) && idx->valuedouble >= 0 && idx->valuedouble < (double)out.tracks.size()) out.index = (int)idx->valuedouble;
    if (cJSON_IsNumber(pos) && pos->valuedouble > 0 && pos->valuedouble < 86400000.0) out.positionMs = (int64_t)pos->valuedouble;
    cJSON_Delete(root);
    return !out.tracks.empty();
}

bool saveSession(const std::string& path, const Session& s) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddNumberToObject(root, "index", s.index);
    cJSON_AddNumberToObject(root, "positionMs", (double)s.positionMs);
    cJSON* arr = cJSON_AddArrayToObject(root, "tracks");
    size_t count = 0;
    for (const Track& t : s.tracks) {
        if (++count > kMaxSessionTracks) break;
        cJSON* e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", t.id.c_str());
        cJSON_AddStringToObject(e, "name", t.name.c_str());
        cJSON_AddStringToObject(e, "artist", t.artist.c_str());
        cJSON_AddStringToObject(e, "album", t.album.c_str());
        cJSON_AddNumberToObject(e, "durationMs", (double)t.durationMs);
        cJSON_AddItemToArray(arr, e);
    }
    char* text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!text) return false;
    const std::string tmp = path + ".tmp";
    bool ok = false;
    if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
        const size_t len = std::char_traits<char>::length(text);
        ok = std::fwrite(text, 1, len, f) == len;
        ok = (std::fclose(f) == 0) && ok;
    }
    cJSON_free(text);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

void NowPlaying::trackQueued(uint64_t submittedFrames, const TrackInfo& t) { pending_.push_back({submittedFrames, t}); }

bool NowPlaying::poll(uint64_t playedFrames, TrackInfo& out) {
    if (pending_.empty() || playedFrames < pending_.front().at) return false;
    // several tracks can have become audible between two polls (very short tracks): report the latest
    while (pending_.size() > 1 && playedFrames >= pending_[1].at) pending_.pop_front();
    current_ = pending_.front().track;
    currentStart_ = pending_.front().at;
    haveCurrent_ = true;
    pending_.pop_front();
    out = current_;
    return true;
}

int64_t NowPlaying::positionMs(uint64_t playedFrames) const {
    if (!haveCurrent_ || playedFrames < currentStart_) return 0;
    return current_.startOffsetMs + (int64_t)((playedFrames - currentStart_) * 1000ull / 48000ull);
}

void NowPlaying::reset() {
    pending_.clear();
    current_ = TrackInfo();
    currentStart_ = 0;
    haveCurrent_ = false;
}

std::string toastText(const TrackInfo& t, size_t maxBytes) {
    std::string s = "Now playing: " + (t.name.empty() ? std::string("Unknown") : t.name);
    if (!t.artist.empty()) s += " - " + t.artist;
    // drop control characters (a stray newline would break the notification)
    for (char& c : s) if ((unsigned char)c < 0x20) c = ' ';
    if (s.size() <= maxBytes) return s;
    size_t cut = maxBytes > 3 ? maxBytes - 3 : maxBytes;
    while (cut > 0 && (((unsigned char)s[cut]) & 0xC0) == 0x80) cut--; // never split a UTF-8 sequence
    return s.substr(0, cut) + "...";
}

} // namespace bgm
