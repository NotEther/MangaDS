#pragma once
// Finds the panels of a manga page, so each one can fill the top screen.
#include "scaler.h"

struct Box {
    int x, y, w, h;
};

// Panels in reading order, in pixels of an Upright page. Returns the whole page when unsure.
std::vector<Box> findPanels(const Bitmap& page, bool leftToRight);

// Camera stops: one per panel, or several for panels too large to read at once.
struct Stop {
    Box area;     // page area that the screen shows
    float scale;  // screen pixels per page pixel
};
std::vector<Stop> makeStops(const std::vector<Box>& panels, int pageW, int pageH, bool leftToRight);
