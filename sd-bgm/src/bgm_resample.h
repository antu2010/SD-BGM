// bgm_resample.h -- any channel count / sample rate -> stereo at the output rate (pure, tested on a PC by tests/test_resample.cpp).
//
// Linear interpolation: simple, cheap on the Wii U's CPU and fine for background music. Mono is copied to both sides; more
// than two channels keep the first two (front left / right).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bgm {

class StereoResampler {
public:
    void configure(int inRate, int inChannels, int outRate) {
        inCh_ = inChannels < 1 ? 1 : inChannels;
        passthrough_ = inRate == outRate || inRate <= 0 || outRate <= 0;
        step_ = passthrough_ ? 0 : (((int64_t)inRate) << 32) / outRate;     // input frames per output frame, as a 32.32 fixed-point number
        reset();
    }
    void reset() { pos_ = 0; prevL_ = prevR_ = 0; }

    // Converts `inFrames` frames of interleaved 16-bit samples and appends the stereo result to `out`.
    // Positions are exact integers (32.32), so the result does not depend on how the input is cut into pieces.
    void process(const int16_t* in, size_t inFrames, std::vector<int16_t>& out) {
        if (inFrames == 0) return;
        stereo_.resize(inFrames * 2);
        for (size_t i = 0; i < inFrames; i++) {
            const int16_t l = in[i * (size_t)inCh_];
            stereo_[i * 2] = l;
            stereo_[i * 2 + 1] = inCh_ >= 2 ? in[i * (size_t)inCh_ + 1] : l;
        }
        if (passthrough_) { out.insert(out.end(), stereo_.begin(), stereo_.end()); return; }
        const int64_t n = (int64_t)inFrames;
        for (;;) {
            const int64_t i = pos_ >> 32;                                         // the input frame before the output sample (-1 = the last of the previous piece)
            if (i + 1 >= n) break;
            const int64_t frac = pos_ & 0xFFFFFFFFLL;                             // how far towards the next one, 0 .. 2^32
            const int64_t l0 = i < 0 ? prevL_ : stereo_[(size_t)i * 2], r0 = i < 0 ? prevR_ : stereo_[(size_t)i * 2 + 1];
            const int64_t l1 = stereo_[(size_t)(i + 1) * 2], r1 = stereo_[(size_t)(i + 1) * 2 + 1];
            out.push_back((int16_t)(l0 + (((l1 - l0) * frac) >> 32)));
            out.push_back((int16_t)(r0 + (((r1 - r0) * frac) >> 32)));
            pos_ += step_;
        }
        pos_ -= n << 32;
        prevL_ = stereo_[(size_t)(n - 1) * 2];
        prevR_ = stereo_[(size_t)(n - 1) * 2 + 1];
    }

private:
    int inCh_ = 2;
    int64_t step_ = 0, pos_ = 0;
    bool passthrough_ = true;
    int16_t prevL_ = 0, prevR_ = 0;
    std::vector<int16_t> stereo_;
};

} // namespace bgm
