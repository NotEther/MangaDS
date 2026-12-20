#pragma once
// Software drawing into a 3DS framebuffer (BGR8, columns stored bottom to top, 240px tall).
#include <cstdint>
#include <string>
#include <vector>

struct Color {
    uint8_t r, g, b;
};

struct Rect {
    int x, y, w, h;
    bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

struct Glyph {
    uint16_t offset;
    uint8_t w, h;
    int8_t x, y;
    uint8_t advance;
};
struct Font {
    const uint8_t* bits;
    const Glyph* glyphs;
    int line;
};
extern const Font& titleFont;
extern const Font& bodyFont;
const Font& titleFor(const std::string& s);  // title font that has this text's letters

int textWidth(const Font& f, const std::string& s);
// Shortens with an ellipsis when too wide.
std::string fitText(const Font& f, const std::string& s, int width);
std::vector<std::string> wrapText(const Font& f, const std::string& s, int width, int maxLines);

class Canvas {
public:
    Canvas(uint8_t* fb, int width) : fb_(fb), w_(width), clip_{0, 0, width, 240} {}
    // A canvas for a display that doesn't need redrawing: ignores all drawing.
    static Canvas off(uint8_t* fb) { return Canvas(fb, 0); }
    uint8_t* pixels() { return fb_; }
    bool active() const { return w_ > 0; }
    void clip(Rect r);
    void unclip() { clip_ = {0, 0, w_, 240}; }

    void fill(Rect r, Color c);
    void blend(Rect r, Color c, int alpha);  // alpha 0-256
    void image(int x, int y, int w, int h, const uint16_t* rgb565);
    void text(const Font& f, int x, int y, const std::string& s, Color c);
    // Print dots that grow from the top left corner to the bottom right.
    void halftone(Rect r, Color c);
    void dot(int cx, int cy, int size, Color c);  // size 0-8

    // Slanted panel: everything left of a line that leans 1px left every 10 rows.
    void slantImage(int edge, int w, int h, const uint16_t* rgb565);
    void slantFill(int from, int to, Color c);
    // Fills down to the bottom, with the top edge rising towards the right.
    void sheet(int y, int rise, Color c);

private:
    uint8_t* at(int x, int y) { return fb_ + (x * 240 + 239 - y) * 3; }
    void column(int x, int y0, int y1, Color c);
    bool cut(Rect& r) const;

    uint8_t* fb_;
    int w_;
    Rect clip_;
};
