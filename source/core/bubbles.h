#pragma once
// Finds the speech bubble around a touched point, so it can be shown enlarged.
#include "panels.h"

class Bubbles {
public:
    void load(const Bitmap& page);  // any order; keeps a small black-and-white map of the page
    // The bubble at a point, in pixels of that page. False when there is no clear outline.
    bool find(int x, int y, Box& out);

private:
    bool flood(int seed, int gap, Box& out);
    int w_ = 0, h_ = 0, k_ = 1, page_ = 0;  // page_: width of a single page
    std::vector<uint8_t> room_;  // distance to the nearest ink, 0 to 3
    std::vector<uint16_t> seen_;
    uint16_t round_ = 0, first_ = 1;  // marks of this search are first_ or later
    std::vector<int> todo_, left_, right_;
};
