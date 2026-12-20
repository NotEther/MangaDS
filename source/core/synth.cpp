#include "synth.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
const float kPi = 3.14159265f;
const int kEighth = kRate * 60 / 74 / 2;  // 74 beats a minute
const int kBars = 16;

// One character per eighth note: c d e g a is the pentatonic scale, capitals an octave up.
const char* const kMelody[kBars] = {
    "e..g..a.", "g..e....", "a..C..a.", "g...e.d.", "e..g..a.", "D..C..a.", "C.......", "..a.g.e.",
    "d..e..g.", "e..g..C.", "a...C.D.", "D..C..a.", "a..g..e.", "g..e..d.", "c..d..e.", "d.......",
};
// Bass note, then the chord above it.
const uint8_t kChords[kBars][5] = {
    {41, 57, 60, 64, 67}, {40, 55, 59, 62, 67}, {38, 57, 60, 65, 69}, {36, 55, 59, 64, 67},
    {41, 57, 60, 64, 69}, {43, 55, 60, 62, 67}, {45, 55, 60, 64, 67}, {45, 57, 60, 64, 67},
    {38, 57, 60, 65, 69}, {40, 55, 59, 62, 67}, {41, 57, 60, 64, 69}, {43, 57, 59, 62, 67},
    {41, 57, 60, 64, 67}, {40, 55, 59, 64, 67}, {38, 57, 60, 65, 69}, {43, 55, 60, 62, 67},
};

float hz(int note) { return 440 * powf(2, (note - 69) / 12.f); }

int melodyNote(char c) {
    static const char names[] = "cdega";
    static const uint8_t notes[] = {72, 74, 76, 79, 81};
    const char* p = strchr(names, c | 32);
    return c == '.' || !p ? 0 : notes[p - names] + (c < 'a' ? 12 : 0);
}
}  // namespace

Synth::Synth() : echo_(kRate * 60 / 74 * 3 / 4) {
    for (int i = 0; i <= kTable; i++) {
        float a = 2 * kPi * i / kTable;
        soft_[i] = sinf(a) + 0.18f * sinf(2 * a) + 0.05f * sinf(3 * a);
        pluck_[i] = 0.8f * (sinf(a) + 0.45f * sinf(2 * a) + 0.28f * sinf(3 * a) + 0.12f * sinf(5 * a));
    }
}

void Synth::note(const float* wave, int midi, float level, float seconds, float attack) {
    Voice* v = &voices_[0];
    for (auto& x : voices_)
        if (x.level < v->level) v = &x;  // the quietest one is the least missed
    v->wave = wave;
    v->phase = 0;
    v->step = hz(midi) * kTable / kRate;
    v->level = level;
    v->fade = expf(-1 / (seconds * kRate));
    v->rise = 0;
    v->riseStep = 1 / (attack * kRate);
}

void Synth::tick() {
    const int bar = step_ / 8, beat = step_ % 8;
    const uint8_t* c = kChords[bar];
    if (beat == 0) {
        note(soft_, c[0], 0.20f, 1.3f, 0.01f);
        for (int i = 1; i < 5; i++) note(soft_, c[i], 0.052f, 1.6f, 0.03f);
    }
    if (beat == 5) note(soft_, c[0] + 7, 0.11f, 0.6f, 0.01f);
    if (beat == 3)
        for (int i = 2; i < 5; i++) note(soft_, c[i], 0.032f, 0.7f, 0.02f);
    if (beat % 2 == 1) note(pluck_, c[1 + (beat / 2 + bar) % 4] + 12, 0.022f, 0.35f, 0.004f);
    if (int m = melodyNote(kMelody[bar][beat])) note(pluck_, m, 0.12f, 0.7f, 0.004f);
    brush_ = beat % 4 == 2 ? 0.030f : beat % 2 ? 0.010f : 0;
    step_ = (step_ + 1) % (kBars * 8);
}

void Synth::render(int16_t* out, int n) {
    float mix[64];
    while (n > 0) {
        if (left_ == 0) {
            tick();
            // Off-beats come a little late, for a relaxed swing.
            left_ = step_ & 1 ? kEighth * 11 / 10 : kEighth * 9 / 10;
        }
        const int k = std::min(std::min(n, left_), 64);
        memset(mix, 0, sizeof mix);
        for (auto& v : voices_) {
            if (v.level < 0.0004f) continue;
            for (int i = 0; i < k; i++) {
                int p = (int)v.phase;
                float f = v.phase - p, s = v.wave[p] + (v.wave[p + 1] - v.wave[p]) * f;
                if (v.rise < 1) v.rise = std::min(1.f, v.rise + v.riseStep);
                mix[i] += s * v.level * v.rise;
                v.level *= v.fade;
                v.phase += v.step;
                if (v.phase >= kTable) v.phase -= kTable;
            }
        }
        for (int i = 0; i < k; i++) {
            noise_ = noise_ * 1664525 + 1013904223;
            float w = (int32_t)noise_ / 2147483648.f;
            hiss_ += (w - hiss_) * 0.5f;
            float s = mix[i] + (w - hiss_) * brush_;
            brush_ *= 0.9985f;
            float wet = echo_[echoAt_];
            if (fabsf(wet) < 1e-5f) wet = 0;
            echo_[echoAt_] = s * 0.35f + wet * 0.35f;
            if (++echoAt_ == (int)echo_.size()) echoAt_ = 0;
            s += wet * 0.6f;
            s = std::min(std::max(s, -1.f), 1.f);
            out[i] = (int16_t)(s * 32000);
        }
        out += k;
        n -= k;
        left_ -= k;
    }
}

// ---- Interface sounds
std::vector<int16_t> Synth::effect(Sfx which) {
    struct Tone {
        float at, from, to, level, fade;  // seconds, Hz, Hz, 0-1, seconds
    };
    std::vector<Tone> tones;
    float length = 0.1f, paper = 0;
    switch (which) {
        case Sfx::Move: length = 0.04f; tones = {{0, 1050, 700, 0.30f, 0.008f}}; break;
        case Sfx::Open: length = 0.26f; tones = {{0, 784, 784, 0.28f, 0.05f}, {0.055f, 1175, 1175, 0.30f, 0.07f}}; break;
        case Sfx::Back: length = 0.22f; tones = {{0, 880, 880, 0.26f, 0.04f}, {0.05f, 587, 587, 0.28f, 0.06f}}; break;
        case Sfx::Toggle: length = 0.09f; tones = {{0, 660, 990, 0.30f, 0.025f}}; break;
        case Sfx::Page: length = 0.24f; paper = 0.55f; break;
        case Sfx::Error: length = 0.28f; tones = {{0, 233, 220, 0.36f, 0.06f}, {0.11f, 185, 175, 0.38f, 0.07f}}; break;
        case Sfx::Done:
            length = 0.6f;
            tones = {{0, 784, 784, 0.2f, 0.1f}, {0.07f, 988, 988, 0.2f, 0.1f}, {0.14f, 1175, 1175, 0.2f, 0.1f}, {0.21f, 1568, 1568, 0.22f, 0.12f}};
            break;
        case Sfx::Count: break;
    }
    const int n = (int)(length * kRate);
    std::vector<float> mix(n, 0.f);
    for (auto& t : tones) {
        float phase = 0;
        for (int i = (int)(t.at * kRate); i < n; i++) {
            float s = (float)i / kRate - t.at, env = expf(-s / t.fade) * std::min(1.f, s * 700);
            float f = t.to + (t.from - t.to) * expf(-s * 90);
            phase += 2 * kPi * f / kRate;
            mix[i] += (sinf(phase) + 0.25f * sinf(2 * phase) * env) * env * t.level;
        }
    }
    if (paper > 0) {  // a page turning: filtered noise that sweeps up, with a soft flap at the end
        uint32_t r = 12345;
        float low = 0, band = 0;
        for (int i = 0; i < n; i++) {
            float p = (float)i / n;
            r = r * 1664525 + 1013904223;
            float w = (int32_t)r / 2147483648.f;
            float f = 0.25f + 0.65f * p;
            low += f * band;
            band += f * (w - low - 0.9f * band);
            float env = p < 0.75f ? p * p * 1.6f : (1 - p) * 3.6f;
            float grain = 0.75f + 0.25f * sinf(p * 70);
            mix[i] += band * env * grain * paper;
        }
    }
    std::vector<int16_t> out(n);
    for (int i = 0; i < n; i++) {
        float end = std::min(1.f, (n - i) / (0.005f * kRate));  // no click when it stops
        out[i] = (int16_t)(std::min(std::max(mix[i] * end, -1.f), 1.f) * 32000);
    }
    return out;
}
