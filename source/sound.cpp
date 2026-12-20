#include "sound.h"
#include "platform.h"
#include <cmath>

static float loudness(int level) { return powf(level / 5.f, 1.6f); }

void Sound::start() {
    works_ = plat::audioStart(kRate);
    if (!works_) return;
    synth_.reset(new Synth);
    for (int i = 0; i < (int)Sfx::Count; i++) {
        std::vector<int16_t> s = Synth::effect((Sfx)i);
        plat::soundLoad(i, s.data(), (int)s.size());
    }
    plat::musicVolume(0);
}

void Sound::stop() {
    if (works_) plat::audioStop();
    works_ = false;
}

void Sound::play(Sfx s) {
    if (works_ && sounds_) plat::soundPlay((int)s, loudness(sounds_));
}

void Sound::update(bool music, int musicLevel, int soundLevel) {
    sounds_ = soundLevel;
    if (!works_) return;
    float target = music ? loudness(musicLevel) : 0, step = 0.02f;
    if (gain_ != target) {
        gain_ = fabsf(target - gain_) <= step ? target : gain_ + (target > gain_ ? step : -step);
        plat::musicVolume(gain_);
    }
    if (gain_ == 0) return;
    const int chunk = 1024;
    // At most two per frame, so catching up never delays the menu.
    for (int i = 0; i < 2; i++) {
        int16_t* b = plat::musicBuffer(chunk);
        if (!b) break;
        synth_->render(b, chunk);
        plat::musicSubmit();
    }
}
