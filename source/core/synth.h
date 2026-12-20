#pragma once
// The app's music and sounds are calculated, not stored, so they cost almost no space.
#include <cstdint>
#include <vector>

const int kRate = 22050;

enum class Sfx { Move, Open, Back, Toggle, Page, Error, Done, Count };

class Synth {
public:
    Synth();
    void render(int16_t* out, int samples);  // the next piece of the endless menu tune
    static std::vector<int16_t> effect(Sfx which);

private:
    static const int kTable = 512;
    struct Voice {
        const float* wave = nullptr;
        float phase = 0, step = 0, level = 0, fade = 0, rise = 0, riseStep = 0;
    };
    void tick();
    void note(const float* wave, int midi, float level, float seconds, float attack);

    float soft_[kTable + 1], pluck_[kTable + 1];
    Voice voices_[18];
    std::vector<float> echo_;
    int echoAt_ = 0, step_ = 0, left_ = 0;
    float brush_ = 0, hiss_ = 0;
    uint32_t noise_ = 1;
};
