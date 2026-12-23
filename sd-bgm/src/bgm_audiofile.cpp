// bgm_audiofile.cpp -- see bgm_audiofile.h.
#include "bgm_audiofile.h"

#include <cstdio>
#include <cstring>
#include <new>

#include "bgm_mp3info.h"

#define DR_MP3_IMPLEMENTATION
#include "../vendor/dr_mp3.h"
#define DR_FLAC_NO_OGG
#define DR_FLAC_IMPLEMENTATION
#include "../vendor/dr_flac.h"
#define DR_WAV_IMPLEMENTATION
#include "../vendor/dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "../vendor/stb_vorbis.c"        // only the declarations: the code is compiled as C (vendor/stb_vorbis.c)

namespace bgm {

namespace {

std::string lowerExtension(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    std::string e = path.substr(dot);
    for (char& c : e) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return e;
}

// ---- MP3: dr_mp3 reading from a FILE that starts at `base` (so a seek can restart the decoder in the middle of the file) ----
struct Mp3Impl {
    FILE* f = nullptr;
    int64_t base = 0;                 // the decoder's byte 0 is this byte of the file
    drmp3 dec;
    bool decOpen = false;
    Mp3Info info;
    int64_t fileSize = 0;

    static size_t onRead(void* u, void* out, size_t n) { return std::fread(out, 1, n, ((Mp3Impl*)u)->f); }
    static drmp3_bool32 onSeek(void* u, int offset, drmp3_seek_origin origin) {
        Mp3Impl* s = (Mp3Impl*)u;
        if (origin == DRMP3_SEEK_SET) return std::fseek(s->f, (long)(s->base + offset), SEEK_SET) == 0;
        if (origin == DRMP3_SEEK_CUR) return std::fseek(s->f, (long)offset, SEEK_CUR) == 0;
        return std::fseek(s->f, (long)offset, SEEK_END) == 0;          // the decoder asks for the end of the file to learn its size
    }
    static drmp3_bool32 onTell(void* u, drmp3_int64* cursor) {
        Mp3Impl* s = (Mp3Impl*)u;
        const long p = std::ftell(s->f);
        if (p < 0) return DRMP3_FALSE;
        *cursor = (drmp3_int64)p - s->base;
        return DRMP3_TRUE;
    }
    bool startDecoder(int64_t atByte) {
        if (decOpen) { drmp3_uninit(&dec); decOpen = false; }
        base = atByte;
        if (std::fseek(f, (long)base, SEEK_SET) != 0) return false;
        decOpen = drmp3_init(&dec, onRead, onSeek, onTell, nullptr, this, nullptr) == DRMP3_TRUE;
        return decOpen;
    }
};

struct OggImpl { stb_vorbis* v = nullptr; int channels = 0; };

} // namespace

AudioFile::Kind AudioFile::kindOf(const std::string& path) {
    const std::string e = lowerExtension(path);
    if (e == ".mp3") return Kind::Mp3;
    if (e == ".flac") return Kind::Flac;
    if (e == ".wav") return Kind::Wav;
    if (e == ".ogg") return Kind::Ogg;
    return Kind::None;
}

bool AudioFile::open(const std::string& path, std::string& error) {
    close();
    const Kind k = kindOf(path);
    if (k == Kind::None) { error = "not a supported file type"; return false; }
    switch (k) {
        case Kind::Mp3: {
            Mp3Impl* m = new (std::nothrow) Mp3Impl();
            if (!m) { error = "out of memory"; return false; }
            m->f = std::fopen(path.c_str(), "rb");
            if (!m->f) { delete m; error = "cannot open the file"; return false; }
            std::fseek(m->f, 0, SEEK_END);
            m->fileSize = (int64_t)std::ftell(m->f);
            std::fseek(m->f, 0, SEEK_SET);
            uint8_t head[8192];
            const size_t got = std::fread(head, 1, sizeof(head), m->f);
            m->info = parseMp3Info(head, got, m->fileSize);
            if (!m->startDecoder(m->info.valid ? m->info.audioStart : 0)) { std::fclose(m->f); delete m; error = "not a valid MP3 file"; return false; }
            rate_ = (int)m->dec.sampleRate;
            channels_ = (int)m->dec.channels;
            durationMs_ = m->info.durationMs;
            impl_ = m;
            break;
        }
        case Kind::Flac: {
            drflac* f = drflac_open_file(path.c_str(), nullptr);
            if (!f) { error = "not a valid FLAC file"; return false; }
            rate_ = (int)f->sampleRate;
            channels_ = (int)f->channels;
            durationMs_ = f->sampleRate ? (int64_t)(f->totalPCMFrameCount * 1000 / f->sampleRate) : 0;
            impl_ = f;
            break;
        }
        case Kind::Wav: {
            drwav* w = new (std::nothrow) drwav();
            if (!w) { error = "out of memory"; return false; }
            if (!drwav_init_file(w, path.c_str(), nullptr)) { delete w; error = "not a valid WAV file"; return false; }
            rate_ = (int)w->sampleRate;
            channels_ = (int)w->channels;
            durationMs_ = w->sampleRate ? (int64_t)(w->totalPCMFrameCount * 1000 / w->sampleRate) : 0;
            impl_ = w;
            break;
        }
        case Kind::Ogg: {
            int err = 0;
            stb_vorbis* v = stb_vorbis_open_filename(path.c_str(), &err, nullptr);
            if (!v) { error = "not a valid OGG Vorbis file"; return false; }
            const stb_vorbis_info vi = stb_vorbis_get_info(v);
            OggImpl* o = new (std::nothrow) OggImpl();
            if (!o) { stb_vorbis_close(v); error = "out of memory"; return false; }
            o->v = v; o->channels = vi.channels;
            rate_ = (int)vi.sample_rate;
            channels_ = vi.channels;
            durationMs_ = vi.sample_rate ? (int64_t)stb_vorbis_stream_length_in_samples64(v) * 1000 / (int64_t)vi.sample_rate : 0;
            impl_ = o;
            break;
        }
        default: break;
    }
    if (rate_ <= 0 || channels_ <= 0) { kind_ = k; close(); error = "the file has no audio"; return false; }
    kind_ = k;
    return true;
}

void AudioFile::close() {
    if (impl_) {
        switch (kind_) {
            case Kind::Mp3: { Mp3Impl* m = (Mp3Impl*)impl_; if (m->decOpen) drmp3_uninit(&m->dec); if (m->f) std::fclose(m->f); delete m; break; }
            case Kind::Flac: drflac_close((drflac*)impl_); break;
            case Kind::Wav: { drwav* w = (drwav*)impl_; drwav_uninit(w); delete w; break; }
            case Kind::Ogg: { OggImpl* o = (OggImpl*)impl_; stb_vorbis_close(o->v); delete o; break; }
            default: break;
        }
    }
    impl_ = nullptr;
    kind_ = Kind::None;
    rate_ = channels_ = 0;
    durationMs_ = 0;
}

bool AudioFile::seekMs(int64_t ms) {
    if (!impl_) return false;
    if (ms < 0) ms = 0;
    switch (kind_) {
        case Kind::Mp3: {
            Mp3Impl* m = (Mp3Impl*)impl_;
            return m->startDecoder(m->info.valid ? mp3SeekByte(m->info, ms) : 0);
        }
        case Kind::Flac: return drflac_seek_to_pcm_frame((drflac*)impl_, (drflac_uint64)(ms * rate_ / 1000)) == DRFLAC_TRUE;
        case Kind::Wav: return drwav_seek_to_pcm_frame((drwav*)impl_, (drwav_uint64)(ms * rate_ / 1000)) == DRWAV_TRUE;
        case Kind::Ogg: return stb_vorbis_seek(((OggImpl*)impl_)->v, (unsigned int)(ms * rate_ / 1000)) != 0;
        default: return false;
    }
}

size_t AudioFile::read(int16_t* out, size_t frames) {
    if (!impl_ || frames == 0) return 0;
    switch (kind_) {
        case Kind::Mp3: return (size_t)drmp3_read_pcm_frames_s16(&((Mp3Impl*)impl_)->dec, frames, out);
        case Kind::Flac: return (size_t)drflac_read_pcm_frames_s16((drflac*)impl_, frames, out);
        case Kind::Wav: return (size_t)drwav_read_pcm_frames_s16((drwav*)impl_, frames, out);
        case Kind::Ogg: {
            OggImpl* o = (OggImpl*)impl_;
            const int n = stb_vorbis_get_samples_short_interleaved(o->v, o->channels, out, (int)(frames * (size_t)o->channels));
            return n > 0 ? (size_t)n : 0;
        }
        default: return 0;
    }
}

} // namespace bgm
