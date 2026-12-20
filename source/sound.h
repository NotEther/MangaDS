#pragma once
// Plays the menu music and interface sounds at the volumes from the settings.
#include "core/synth.h"
#include <memory>

class Sound {
public:
    void start();
    void stop();
    void play(Sfx s);
    void setSounds(int level) { sounds_ = level; }
    // Call every frame. Music fades in and out; a silent tune costs no processor time.
    void update(bool music, int musicLevel, int soundLevel);
    bool works() const { return works_; }

private:
    std::unique_ptr<Synth> synth_;
    bool works_ = false;
    int sounds_ = 0;
    float gain_ = 0;
};
