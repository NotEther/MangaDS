#pragma once
// How much memory one page may use. Running out would close the app, so a page that doesn't
// fit is refused with a message instead. Set once at startup.
#include <cstddef>

struct MemoryLimits {
    size_t file;    // one page as stored, while unpacking it
    size_t decode;  // the stored page plus everything needed to decode it
    size_t screen;  // one decoded page; several of these are kept ready at once
};
const MemoryLimits kLargeMemory = {64u << 20, 80u << 20, 8u << 20};  // New 3DS: 124 MB for the app
const MemoryLimits kSmallMemory = {16u << 20, 20u << 20, 4u << 20};  // older models: 64 MB
inline MemoryLimits memoryLimits = kLargeMemory;

// The console sets this to report how much memory is really free right now. Big allocations
// check it, so a page that doesn't fit is refused with a message instead of closing the app.
inline size_t (*freeMemory)() = nullptr;
inline bool roomFor(unsigned long long bytes) { return !freeMemory || bytes + (4u << 20) <= freeMemory(); }
