#pragma once
// Both screens form one canvas, 400 x 480, with the hinge in the middle. u runs along the
// screens' long side (left to right), v upwards from the bottom edge of the bottom screen,
// which is how the screens store pixels. Turned clockwise, u runs down the page and v across
// it, so every view shares this code.
#include "scaler.h"

const int kScreenH = 240, kCanvasH = 480, kTopW = 400, kBottomW = 320;

struct Place {
    const Bitmap* image;  // in Upright or Sideways order
    int u, v, du, dv;     // canvas rectangle; the image is stretched if its size differs
};

// Draws into a framebuffer (BGR8, columns bottom to top). wide: the top screen has 800 columns.
void drawPlace(uint8_t* fb, bool top, bool wide, const Place& p);
// Draws several at once and blackens only what they leave uncovered.
void drawPlaces(uint8_t* fb, bool top, bool wide, const std::vector<Place>& places);
// Smaller copy of an image in screen order.
void shrinkTo(const Bitmap& from, int w, int h, Bitmap& out);

// Smooth, freely scaled view of an Upright or Sideways page on the top screen. (cx, cy) is the page point
// shown in the middle, and scale is screen pixels per page pixel.
void drawCamera(uint8_t* fb, bool wide, const Bitmap& page, float cx, float cy, float scale);
