#pragma once
// MPayne-nx (2026-11-25, the user's decision: the gunfire limiter on): a look-ahead peak limiter on the stereo output,
// just before the hosts' clamp to 16 bits. Heavy gunfire stacks up to eight 3D gunshots at full level, and the fold
// clamped about 0.45 % of such a stretch's samples (hard clipping, a crackle). The limiter lowers the gain smoothly
// around such peaks instead: the gain needed by every frame of the next kLook is known before the frame is played
// (a 1 ms look-ahead), it is reached over a 1 ms ramp and comes back over about 60 ms. Where nothing reaches the
// ceiling (0.99) the gain is exactly 1 and the samples pass unchanged, only 1 ms later.
//
// How the ceiling holds: need[k] = the gain frame k needs (ceiling / its peak, or 1); hold[k] = the lowest need of the
// last kLook frames, released towards 1 but never above that lowest need; the gain played with frame k - kLook + 1 is
// the mean of the last kLook holds. Each of those holds covers frame k - kLook + 1's need, so their mean is no higher.
#include <algorithm>
#include <cstdint>

namespace audio {

class Limiter {
public:
    static constexpr uint32_t kLook = 48;          // frames of look-ahead and attack: 1 ms at 48 kHz
    // just under full scale (-0.09 dB): a frame at exactly 1.0 lands on the 16-bit limit, which the meters count as
    // clamped and a DAC may overshoot between samples
    static constexpr float kCeiling = 0.99f;
    static constexpr float kRelease = 0.999653f;   // per frame: exp(-1 / (60 ms * 48 kHz))

    // one stereo frame in, the frame kLook - 1 back out (scaled where needed)
    void Process(float& l, float& r) {
        float al = l < 0 ? -l : l, ar = r < 0 ? -r : r;
        float peak = al > ar ? al : ar;
        float need = peak > kCeiling ? kCeiling / peak : 1.0f;
        below_ -= need_[pos_] < 1.0f;
        need_[pos_] = need;
        below_ += need < 1.0f;
        float lowest = 1.0f;
        if (below_) {  // only near a peak: the window's lowest need
            for (float v : need_) lowest = v < lowest ? v : lowest;
        }
        // the release kept as its distance below 1 (steps this small are lost in a float near 1)
        gap_ *= kRelease;
        if (gap_ < 5e-5f) gap_ = 0.0f;  // within 0.0005 dB: back to exactly 1
        if (1.0f - lowest > gap_) gap_ = 1.0f - lowest;
        float hold = gap_ > 0.0f ? std::min(1.0f - gap_, lowest) : 1.0f;
        lowered_ -= hold_[pos_] < 1.0f;
        sum_ -= hold_[pos_];
        hold_[pos_] = hold;
        lowered_ += hold < 1.0f;
        sum_ += hold;
        float gain = 1.0f;
        if (lowered_) {
            gain = float(sum_ / kLook);
        } else {
            sum_ = kLook;  // every hold is 1 again: no rounding carried over
        }
        dl_[pos_] = l;
        dr_[pos_] = r;
        pos_ = pos_ + 1 == kLook ? 0 : pos_ + 1;
        l = dl_[pos_] * gain;  // the oldest frame of the window
        r = dr_[pos_] * gain;
        if (gain < 1.0f) {
            frames_lowered++;
            deepest = std::min(deepest, gain);
        }
    }

    // for the hosts' audio meter: frames played below gain 1, and the lowest gain, since the meter's last line
    uint32_t frames_lowered = 0;
    float deepest = 1.0f;

private:
    float need_[kLook] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                          1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    float hold_[kLook] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                          1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    float dl_[kLook] = {};
    float dr_[kLook] = {};
    double sum_ = kLook;
    float gap_ = 0.0f;  // 1 - the released hold
    uint32_t pos_ = 0, below_ = 0, lowered_ = 0;
};

}  // namespace audio
