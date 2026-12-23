// bgm_mp3info.h -- length and seeking help for MP3 files (pure, tested on a PC by tests/test_audiofile.cpp).
//
// The MP3 decoder (dr_mp3) can only learn a file's length by decoding all of it, and can only seek by decoding from the
// start. Both would take many seconds on a Wii U. So the length is read from the file's first frame (the Xing / Info header
// of variable-bitrate files, or size / bitrate for constant-bitrate ones) and seeking jumps to a place in the file
// (through the Xing table of contents when there is one) and carries on decoding from there.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bgm {

struct Mp3Info {
    bool valid = false;
    int64_t audioStart = 0;       // byte where the first frame begins (after the ID3v2 tag)
    int64_t audioBytes = 0;       // bytes of audio (from the Xing header, else the rest of the file)
    int sampleRate = 0, channels = 0, bitrateKbps = 0;
    int samplesPerFrame = 1152;
    int64_t frames = 0;           // from the Xing / Info header, else 0
    bool hasToc = false;
    uint8_t toc[100] = {0};
    int64_t durationMs = 0;       // 0 = unknown
};

namespace mp3detail {
constexpr int kBitrateV1L3[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
constexpr int kBitrateV2L3[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
constexpr int kRateV1[3] = {44100, 48000, 32000};
inline uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
} // namespace mp3detail

// `head` = the first bytes of the file (a few KB are enough), `fileSize` = the whole file's size.
inline Mp3Info parseMp3Info(const uint8_t* head, size_t len, int64_t fileSize) {
    using namespace mp3detail;
    Mp3Info m;
    size_t pos = 0;
    if (len >= 10 && head[0] == 'I' && head[1] == 'D' && head[2] == '3') {     // ID3v2: 10 bytes + a 28-bit "syncsafe" size
        const int64_t size = ((int64_t)(head[6] & 0x7F) << 21) | ((int64_t)(head[7] & 0x7F) << 14) | ((int64_t)(head[8] & 0x7F) << 7) | (head[9] & 0x7F);
        pos = (size_t)(10 + size + ((head[5] & 0x10) ? 10 : 0));               // + the footer if there is one
    }
    for (; pos + 4 <= len; pos++) {                                              // find the first frame header
        if (head[pos] != 0xFF || (head[pos + 1] & 0xE0) != 0xE0) continue;
        const int version = (head[pos + 1] >> 3) & 3;                            // 3 = MPEG1, 2 = MPEG2, 0 = MPEG2.5
        const int layer = (head[pos + 1] >> 1) & 3;                              // 1 = layer III
        if (version == 1 || layer != 1) continue;
        const int brIdx = (head[pos + 2] >> 4) & 15, srIdx = (head[pos + 2] >> 2) & 3;
        if (brIdx == 0 || brIdx == 15 || srIdx == 3) continue;
        const bool v1 = version == 3;
        const int rate = kRateV1[srIdx] / (v1 ? 1 : (version == 2 ? 2 : 4));
        const int channels = ((head[pos + 3] >> 6) & 3) == 3 ? 1 : 2;
        m.sampleRate = rate; m.channels = channels; m.bitrateKbps = (v1 ? kBitrateV1L3 : kBitrateV2L3)[brIdx];
        m.samplesPerFrame = v1 ? 1152 : 576;
        m.audioStart = (int64_t)pos;
        m.valid = true;
        const size_t side = v1 ? (channels == 1 ? 17 : 32) : (channels == 1 ? 9 : 17);
        const size_t x = pos + 4 + ((head[pos + 1] & 1) ? 0 : 2) + side;        // a CRC (2 bytes) follows the header when bit 0 is 0
        if (x + 8 <= len && ((head[x] == 'X' && head[x + 1] == 'i' && head[x + 2] == 'n' && head[x + 3] == 'g') ||
                             (head[x] == 'I' && head[x + 1] == 'n' && head[x + 2] == 'f' && head[x + 3] == 'o'))) {
            const uint32_t flags = be32(head + x + 4);
            size_t q = x + 8;
            if ((flags & 1) && q + 4 <= len) { m.frames = be32(head + q); q += 4; }
            if ((flags & 2) && q + 4 <= len) { m.audioBytes = be32(head + q); q += 4; }
            if ((flags & 4) && q + 100 <= len) { for (int i = 0; i < 100; i++) m.toc[i] = head[q + i]; m.hasToc = true; }
        }
        break;
    }
    if (!m.valid) return m;
    if (m.audioBytes <= 0 || m.audioBytes > fileSize) m.audioBytes = fileSize > m.audioStart ? fileSize - m.audioStart : 0;
    if (m.frames > 0 && m.sampleRate > 0) m.durationMs = m.frames * m.samplesPerFrame * 1000 / m.sampleRate;
    else if (m.bitrateKbps > 0) m.durationMs = m.audioBytes * 8 / m.bitrateKbps;      // bytes * 8 bits / (kbit/s) = ms
    return m;
}

// The byte in the file to carry on decoding from, for a seek to `ms` (clamped into the file).
inline int64_t mp3SeekByte(const Mp3Info& m, int64_t ms) {
    if (!m.valid || m.durationMs <= 0 || m.audioBytes <= 0 || ms <= 0) return m.audioStart;
    if (ms >= m.durationMs) ms = m.durationMs - 1;
    const double percent = (double)ms * 100.0 / (double)m.durationMs;            // 0..100
    double fraction;
    if (m.hasToc) {
        int i = (int)percent;
        if (i > 99) i = 99;
        const double a = m.toc[i], b = i < 99 ? m.toc[i + 1] : 256.0;
        fraction = (a + (b - a) * (percent - i)) / 256.0;
    } else {
        fraction = percent / 100.0;
    }
    return m.audioStart + (int64_t)(fraction * (double)m.audioBytes);
}

} // namespace bgm
