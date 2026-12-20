#pragma once
// Rewrites a CBZ with pages scaled down for the 3DS screens.
#include <atomic>
#include <cstdint>
#include <string>

struct ShrinkOptions {
    int width = 640;        // 0 keeps each page's own size
    int quality = 78;       // JPEG quality; 0 repacks the pages without changing a single pixel
    bool gray = false;      // black and white even for colour pages
    bool replace = false;   // false writes "Name (640px 78).cbz" next to the original
};

struct ShrinkLevel {
    const char* name;
    int width, quality;
    int pageKb;  // typical size of one black-and-white page, for estimates; 0 = unknown
};
const int kShrinkLevels = 6;
extern const ShrinkLevel kLevels[kShrinkLevels];  // from gentle to strong

struct ShrinkProgress {
    std::atomic<int> page{0}, pages{0};
    std::atomic<bool> cancel{false};
};

struct ShrinkResult {
    std::string path, newPath;  // newPath is empty unless a smaller file was made
    uint64_t before = 0, after = 0;
    std::string note;  // why nothing was made
};

// The original is only replaced after the new file has been read back and checked.
ShrinkResult shrinkCbz(const std::string& path, const ShrinkOptions& opt, uint64_t freeBytes,
                       ShrinkProgress& progress);

// Width a file was shrunk to by this app, or 0.
int shrunkWidth(const std::string& zipComment);

// Cleans up after a power loss during shrinking. Returns true if it changed anything.
bool recoverShrink(const std::string& path);
