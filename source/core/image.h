#pragma once
#include "scaler.h"
#include <string>

struct ImageInfo {
    int srcW = 0, srcH = 0;
    const char* kind = "?";
};

// How large the decoded bitmap should be.
struct Target {
    enum Kind {
        Width,     // a wide, height to match
        Fit,       // inside a box of a x b
        Fill,      // covers a box of a x b
        MaxWidth,  // at most a wide (twice that for double-page spreads), never enlarged
    } kind;
    int a, b;
    Order order = Order::Rgb;
    int dense = 1;  // 2 = twice the detail along the screens' long side, for 800px mode
};

// Size in screen pixels, before any extra density.
void targetSize(const Target& t, int srcW, int srcH, int& w, int& h);
// Reads only the header. Needs the first few KB of the file.
bool imageSize(const std::vector<uint8_t>& start, int& w, int& h);
// Decodes JPEG/PNG/WebP, detected from content.
bool decodeImage(const std::vector<uint8_t>& data, Target target, Bitmap& out, ImageInfo& info,
                 std::string& err);
// Writes grayscale when the page has no real colour, or when asked to.
bool encodeJpeg(const Bitmap& in, int quality, bool forceGray, std::vector<uint8_t>& out);
// Stores the same JPEG picture more tightly: every pixel stays identical. Drops metadata, and
// the colour planes of pages that have nothing in them.
bool repackJpeg(const std::vector<uint8_t>& in, std::vector<uint8_t>& out);
