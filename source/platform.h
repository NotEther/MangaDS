#pragma once
// Everything the app needs from the system. main.cpp implements it for the 3DS and
// tests/test_ui.cpp for the PC, so the whole interface can be tested without a console.
#include <cstdint>
#include <string>

namespace plat {
extern const char* const kMangaDir;
extern const char* const kDataDir;

struct Console {
    const char* name;
    bool isNew;        // faster processor, spare core
    bool wide;         // the top screen can show 800 px; the original 2DS can't
    bool smallMemory;  // 64 MB for the app instead of 124
};
const Console& console();

double nowMs();
uint64_t freeBytes();
void keepAwake(bool on);
bool askText(const char* hint, const std::string& initial, std::string& out, bool digits = false);

// Sound: one looping stream for music plus short samples, all mono 16-bit.
bool audioStart(int rate);  // false when the console can't play sound
void audioStop();
int16_t* musicBuffer(int samples);  // a buffer to fill, or null while all are still queued
void musicSubmit();
void musicVolume(float v);
void soundLoad(int id, const int16_t* data, int samples);
void soundPlay(int id, float volume);

void lock();
void unlock();
struct Guard {
    Guard() { lock(); }
    ~Guard() { unlock(); }
};

// One background thread. wait() sleeps until wake() is called.
bool startWorker(void (*fn)(void*), void* arg);
void joinWorker();
void wake();
void wait();
}  // namespace plat
