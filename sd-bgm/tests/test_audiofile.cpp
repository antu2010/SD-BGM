// Tests for reading song files (MP3, FLAC, WAV, OGG), MP3 length/seek help and the resampler. The test files are made
// with ffmpeg when the test starts (they are not kept in the repository); without ffmpeg these checks are skipped.
#include "../src/bgm_audiofile.h"
#include "../src/bgm_mp3info.h"
#include "../src/bgm_resample.h"
#include "check.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace bgm;

static const char* kDir = "/tmp/sdbgm_testfiles";

static bool make(const std::string& name, const std::string& ffmpegArgs) {
    const std::string cmd = "ffmpeg -loglevel error -y -f lavfi -i \"sine=frequency=440:duration=3\" " + ffmpegArgs + " " + std::string(kDir) + "/" + name;
    return std::system(cmd.c_str()) == 0;
}
static std::string path(const std::string& name) { return std::string(kDir) + "/" + name; }

// Reads the whole file; returns the frames and fills `samples` (interleaved).
static size_t readAll(AudioFile& f, std::vector<int16_t>& samples) {
    std::vector<int16_t> buf(2048 * (size_t)f.channels());
    size_t total = 0;
    for (;;) {
        const size_t n = f.read(buf.data(), 2048);
        if (n == 0) break;
        samples.insert(samples.end(), buf.begin(), buf.begin() + (long)(n * (size_t)f.channels()));
        total += n;
    }
    return total;
}
// A 440 Hz tone crosses zero about 880 times a second; counts the upward crossings of the first channel.
static double toneHz(const std::vector<int16_t>& s, int channels, int rate, size_t from, size_t frames) {
    int up = 0;
    for (size_t i = from + 1; i < from + frames && (i * (size_t)channels) < s.size(); i++)
        if (s[(i - 1) * (size_t)channels] < 0 && s[i * (size_t)channels] >= 0) up++;
    return up * (double)rate / (double)frames;
}
static double rms(const std::vector<int16_t>& s, size_t from, size_t count) {
    double sum = 0; size_t n = 0;
    for (size_t i = from; i < from + count && i < s.size(); i++) { sum += (double)s[i] * s[i]; n++; }
    return n ? std::sqrt(sum / (double)n) : 0;
}

struct Case { const char* name; const char* args; int rate; int channels; AudioFile::Kind kind; double tolMs; };

static void testFormats() {
    const Case cases[] = {
        {"cbr.mp3", "-c:a libmp3lame -b:a 128k -ar 44100 -ac 2", 44100, 2, AudioFile::Kind::Mp3, 120},
        {"vbr.mp3", "-c:a libmp3lame -q:a 4 -ar 44100 -ac 2", 44100, 2, AudioFile::Kind::Mp3, 120},
        {"mono22.mp3", "-c:a libmp3lame -b:a 64k -ar 22050 -ac 1", 22050, 1, AudioFile::Kind::Mp3, 150},
        {"st.flac", "-c:a flac -ar 44100 -ac 2", 44100, 2, AudioFile::Kind::Flac, 5},
        {"f48.flac", "-c:a flac -ar 48000 -ac 2", 48000, 2, AudioFile::Kind::Flac, 5},
        {"st.wav", "-c:a pcm_s16le -ar 44100 -ac 2", 44100, 2, AudioFile::Kind::Wav, 5},
        {"mono8.wav", "-c:a pcm_s16le -ar 8000 -ac 1", 8000, 1, AudioFile::Kind::Wav, 5},
        {"st.ogg", "-c:a libvorbis -q:a 4 -ar 44100 -ac 2", 44100, 2, AudioFile::Kind::Ogg, 30},
    };
    for (const Case& c : cases) {
        std::printf("  %s\n", c.name);
        CHECK(make(c.name, c.args));
        AudioFile f;
        std::string err;
        CHECK(f.open(path(c.name), err));
        if (!f.isOpen()) { std::printf("    open failed: %s\n", err.c_str()); continue; }
        CHECK_EQ(f.sampleRate(), c.rate);
        CHECK_EQ(f.channels(), c.channels);
        CHECK_NEAR((double)f.durationMs(), 3000.0, c.tolMs);                    // the length is known without decoding
        std::vector<int16_t> s;
        const size_t frames = readAll(f, s);
        CHECK_NEAR((double)frames / c.rate, 3.0, 0.15);                         // the whole 3 s came out
        CHECK(rms(s, (size_t)c.rate * (size_t)c.channels, (size_t)c.rate * (size_t)c.channels) > 1500.0);       // it is sound, not silence (ffmpeg's sine is quiet: about 2900)
        CHECK_NEAR(toneHz(s, c.channels, c.rate, (size_t)c.rate / 2, (size_t)c.rate), 440.0, 8.0);                // and it is the 440 Hz tone
        // seek to the middle: about 1.5 s are left, still the same tone
        CHECK(f.seekMs(1500));
        std::vector<int16_t> t;
        const size_t left = readAll(f, t);
        CHECK_NEAR((double)left / c.rate, 1.5, c.kind == AudioFile::Kind::Mp3 ? 0.35 : 0.1);
        if (left > (size_t)c.rate / 2) CHECK_NEAR(toneHz(t, c.channels, c.rate, (size_t)c.rate / 4, (size_t)c.rate / 2), 440.0, 15.0);
        // and back to the start
        CHECK(f.seekMs(0));
        std::vector<int16_t> u;
        CHECK(readAll(f, u) > (size_t)(c.rate * 2));
        f.close();
        CHECK(!f.isOpen());
    }
}

static void testErrors() {
    AudioFile f;
    std::string err;
    CHECK(!f.open(path("does-not-exist.mp3"), err));
    CHECK(!err.empty());
    CHECK(!f.open("/tmp/sdbgm_testfiles/readme.txt", err));
    FILE* x = std::fopen(path("junk.mp3").c_str(), "wb"); const char junk[] = "this is not music at all, just text bytes ........"; std::fwrite(junk, 1, sizeof(junk), x); std::fclose(x);
    CHECK(!f.open(path("junk.mp3"), err));
    x = std::fopen(path("junk.flac").c_str(), "wb"); std::fwrite(junk, 1, sizeof(junk), x); std::fclose(x);
    CHECK(!f.open(path("junk.flac"), err));
    x = std::fopen(path("junk.ogg").c_str(), "wb"); std::fwrite(junk, 1, sizeof(junk), x); std::fclose(x);
    CHECK(!f.open(path("junk.ogg"), err));
    x = std::fopen(path("junk.wav").c_str(), "wb"); std::fwrite(junk, 1, sizeof(junk), x); std::fclose(x);
    CHECK(!f.open(path("junk.wav"), err));
    CHECK(!f.isOpen());
    CHECK_EQ(f.read(nullptr, 10), (size_t)0);                                   // nothing open: nothing to read, no crash
    CHECK(!f.seekMs(100));
}

static void testKinds() {
    CHECK(AudioFile::kindOf("a/b/Song.MP3") == AudioFile::Kind::Mp3);
    CHECK(AudioFile::kindOf("x.Flac") == AudioFile::Kind::Flac);
    CHECK(AudioFile::kindOf("x.wav") == AudioFile::Kind::Wav);
    CHECK(AudioFile::kindOf("x.ogg") == AudioFile::Kind::Ogg);
    CHECK(AudioFile::kindOf("x.m4a") == AudioFile::Kind::None);
    CHECK(AudioFile::kindOf("x.opus") == AudioFile::Kind::None);
    CHECK(AudioFile::kindOf("noextension") == AudioFile::Kind::None);
    CHECK(AudioFile::kindOf("dir.mp3/file") == AudioFile::Kind::None);          // a dot in a folder name is not an extension
    CHECK(AudioFile::kindOf("") == AudioFile::Kind::None);
}

static void testMp3Info() {
    // a CBR file: the length comes from size / bitrate
    FILE* f = std::fopen(path("cbr.mp3").c_str(), "rb");
    CHECK(f != nullptr);
    if (!f) return;
    std::vector<uint8_t> head(8192);
    const size_t n = std::fread(head.data(), 1, head.size(), f);
    std::fseek(f, 0, SEEK_END);
    const int64_t size = std::ftell(f);
    std::fclose(f);
    Mp3Info m = parseMp3Info(head.data(), n, size);
    CHECK(m.valid);
    CHECK_EQ(m.sampleRate, 44100);
    CHECK_EQ(m.channels, 2);
    CHECK_EQ(m.bitrateKbps, 128);
    CHECK_NEAR((double)m.durationMs, 3000.0, 120.0);
    CHECK(m.audioStart >= 0 && m.audioBytes > 0);
    // seek bytes grow with time and stay inside the file
    int64_t last = -1;
    for (int64_t ms = 0; ms <= 3000; ms += 250) {
        const int64_t b = mp3SeekByte(m, ms);
        CHECK(b >= last);
        CHECK(b >= m.audioStart && b <= size);
        last = b;
    }
    // a VBR file has a table of contents
    f = std::fopen(path("vbr.mp3").c_str(), "rb");
    CHECK(f != nullptr);
    if (!f) return;
    const size_t n2 = std::fread(head.data(), 1, head.size(), f);
    std::fseek(f, 0, SEEK_END);
    const int64_t size2 = std::ftell(f);
    std::fclose(f);
    Mp3Info v = parseMp3Info(head.data(), n2, size2);
    CHECK(v.valid);
    CHECK(v.frames > 0);                                                        // the Xing header gave the exact frame count
    CHECK(v.hasToc);
    CHECK_NEAR((double)v.durationMs, 3000.0, 60.0);
    // mono 22 kHz (MPEG-2: 576 samples per frame)
    f = std::fopen(path("mono22.mp3").c_str(), "rb");
    if (f) {
        const size_t n3 = std::fread(head.data(), 1, head.size(), f);
        std::fseek(f, 0, SEEK_END);
        const int64_t size3 = std::ftell(f);
        std::fclose(f);
        const Mp3Info w = parseMp3Info(head.data(), n3, size3);
        CHECK(w.valid); CHECK_EQ(w.sampleRate, 22050); CHECK_EQ(w.channels, 1); CHECK_EQ(w.samplesPerFrame, 576);
        CHECK_NEAR((double)w.durationMs, 3000.0, 150.0);
    }
    // junk and tiny inputs never crash and are not "valid"
    const uint8_t junk[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    CHECK(!parseMp3Info(junk, sizeof(junk), 16).valid);
    CHECK(!parseMp3Info(junk, 0, 0).valid);
    const uint8_t id3[10] = {'I', 'D', '3', 3, 0, 0, 0, 0, 0x7F, 0x7F};         // a tag that claims to be bigger than the data
    CHECK(!parseMp3Info(id3, sizeof(id3), 100).valid);
    CHECK_EQ(mp3SeekByte(Mp3Info(), 1000), (int64_t)0);                         // no info: from the start
}

static void testResampler() {
    // 44.1 kHz stereo sine -> 48 kHz: the length scales and the tone stays 440 Hz
    std::vector<int16_t> in(44100 * 2);
    for (size_t i = 0; i < 44100; i++) { const int16_t v = (int16_t)(8000 * std::sin(2 * 3.14159265358979 * 440 * (double)i / 44100.0)); in[i * 2] = v; in[i * 2 + 1] = (int16_t)-v; }
    StereoResampler r;
    r.configure(44100, 2, 48000);
    std::vector<int16_t> whole;
    r.process(in.data(), 44100, whole);
    CHECK_NEAR((double)whole.size() / 2, 48000.0, 3.0);
    CHECK_NEAR(toneHz(whole, 2, 48000, 4800, 38400), 440.0, 3.0);
    CHECK(whole[2 * 1000] == -whole[2 * 1000 + 1] || std::abs(whole[2 * 1000] + whole[2 * 1000 + 1]) <= 2);          // the channels stay apart
    // the result does not depend on how the input is cut into pieces
    StereoResampler q;
    q.configure(44100, 2, 48000);
    std::vector<int16_t> chunked;
    size_t at = 0;
    const size_t sizes[] = {1, 7, 1000, 513, 4096, 33, 2048};
    for (size_t k = 0; at < 44100; k++) { const size_t n = std::min(sizes[k % 7], 44100 - at); q.process(in.data() + at * 2, n, chunked); at += n; }
    CHECK(std::abs((long)chunked.size() - (long)whole.size()) <= 4);
    size_t same = 0;
    for (size_t i = 0; i < std::min(chunked.size(), whole.size()); i++) if (chunked[i] == whole[i]) same++;
    CHECK(same == std::min(chunked.size(), whole.size()));                       // identical, sample for sample
    // same rate: only the channels are converted
    StereoResampler m;
    m.configure(48000, 1, 48000);
    const int16_t mono[4] = {1, 2, 3, 4};
    std::vector<int16_t> o;
    m.process(mono, 4, o);
    CHECK_EQ(o.size(), (size_t)8);
    CHECK(o[0] == 1 && o[1] == 1 && o[6] == 4 && o[7] == 4);
    // 6 channels keep the front pair; 8 kHz mono -> 48 kHz is 6x as long
    StereoResampler s6;
    s6.configure(48000, 6, 48000);
    const int16_t six[12] = {10, 20, 30, 40, 50, 60, 11, 21, 31, 41, 51, 61};
    o.clear();
    s6.process(six, 2, o);
    CHECK(o.size() == 4 && o[0] == 10 && o[1] == 20 && o[2] == 11 && o[3] == 21);
    StereoResampler lo;
    lo.configure(8000, 1, 48000);
    std::vector<int16_t> p(8000, 1000), big;
    lo.process(p.data(), 8000, big);
    CHECK_NEAR((double)big.size() / 2, 48000.0, 8.0);
    CHECK(big[1000] == 1000);                                                    // a constant stays constant
    // a rate lower than the output, many tiny chunks: no sample is lost or invented
    StereoResampler tiny;
    tiny.configure(22050, 2, 48000);
    std::vector<int16_t> acc, src(22050 * 2, 500);
    for (size_t i = 0; i < 22050; i++) tiny.process(src.data() + i * 2, 1, acc);
    CHECK_NEAR((double)acc.size() / 2, 48000.0, 4.0);
    // empty input is fine
    std::vector<int16_t> none;
    tiny.process(nullptr, 0, none);
    CHECK(none.empty());
}

int main() {
    std::system((std::string("mkdir -p ") + kDir + " && echo hello > " + kDir + "/readme.txt").c_str());
    if (std::system("ffmpeg -version >/dev/null 2>&1") != 0) { std::printf("ffmpeg not found: file tests skipped\n"); testKinds(); testResampler(); return check::finish("test_audiofile"); }
    testKinds(); testFormats(); testErrors(); testMp3Info(); testResampler();
    return check::finish("test_audiofile");
}
