// bgm_audiofile.h -- reads a song file from the SD card: MP3, FLAC, WAV and OGG Vorbis (small public-domain decoders from
// vendor/: dr_mp3, dr_flac, dr_wav, stb_vorbis -- no FFmpeg, no server).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace bgm {

class AudioFile {
public:
    enum class Kind { None, Mp3, Flac, Wav, Ogg };

    AudioFile() = default;
    ~AudioFile() { close(); }
    AudioFile(const AudioFile&) = delete;
    AudioFile& operator=(const AudioFile&) = delete;

    // By the file name's ending (".mp3", ".flac", ".wav", ".ogg", any case). Kind::None = not a song we can play.
    static Kind kindOf(const std::string& path);
    static bool isSupported(const std::string& path) { return kindOf(path) != Kind::None; }

    bool open(const std::string& path, std::string& error);
    void close();
    bool isOpen() const { return kind_ != Kind::None; }

    int sampleRate() const { return rate_; }
    int channels() const { return channels_; }
    int64_t durationMs() const { return durationMs_; }     // 0 = unknown
    // Moves to `ms` (MP3: close to it, see bgm_mp3info.h; the others: exact). false if it is not possible.
    bool seekMs(int64_t ms);
    // Up to `frames` frames of interleaved 16-bit samples, in the file's own rate and channel count. 0 = the end (or an error).
    size_t read(int16_t* out, size_t frames);

private:
    Kind kind_ = Kind::None;
    void* impl_ = nullptr;
    int rate_ = 0, channels_ = 0;
    int64_t durationMs_ = 0;
};

} // namespace bgm
