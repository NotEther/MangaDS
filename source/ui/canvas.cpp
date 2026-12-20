#include "canvas.h"
#include "font_data.h"
#include <algorithm>
#include <cmath>
#include <cstring>

const Font& titleFont = kTitle;
const Font& bodyFont = kBody;
const Font& titleFor(const std::string& s) {
    return s.find('\xd0') != std::string::npos || s.find('\xd1') != std::string::npos ? kTitleRu : kTitle;
}

// ---- Text
static int nextCode(const std::string& s, size_t& i) {
    unsigned char c = s[i++];
    if (c < 0x80) return c;
    int cp = c >= 0xf0 ? c & 7 : c >= 0xe0 ? c & 15 : c & 31;
    while (i < s.size() && ((unsigned char)s[i] & 0xc0) == 0x80) cp = cp << 6 | ((unsigned char)s[i++] & 63);
    return cp;
}

static const Glyph& glyphFor(const Font& f, int cp) {
    if (cp >= 0x20 && cp < 0x7f) return f.glyphs[cp - 0x20];
    if (cp >= 0x410 && cp < 0x450) return f.glyphs[95 + cp - 0x410];
    for (size_t i = 0; i < sizeof kExtraCodes / sizeof *kExtraCodes; i++)
        if (kExtraCodes[i] == cp) return f.glyphs[159 + i];
    return f.glyphs['?' - 0x20];
}

int textWidth(const Font& f, const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) w += glyphFor(f, nextCode(s, i)).advance;
    return w;
}

std::string fitText(const Font& f, const std::string& s, int width) {
    if (textWidth(f, s) <= width) return s;
    int w = glyphFor(f, 0x2026).advance;
    size_t i = 0, keep = 0;
    while (i < s.size()) {
        w += glyphFor(f, nextCode(s, i)).advance;
        if (w > width) break;
        keep = i;
    }
    while (keep && s[keep - 1] == ' ') keep--;
    return s.substr(0, keep) + "\xe2\x80\xa6";
}

std::vector<std::string> wrapText(const Font& f, const std::string& s, int width, int maxLines) {
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < s.size()) {
        if ((int)lines.size() == maxLines - 1) {
            lines.push_back(fitText(f, s.substr(pos), width));
            break;
        }
        size_t i = pos, space = 0, end = pos;
        int w = 0;
        while (i < s.size()) {
            size_t start = i;
            int cp = nextCode(s, i);
            w += glyphFor(f, cp).advance;
            if (cp == ' ') space = start;
            if (w > width && cp != ' ') break;
            end = i;
        }
        if (end < s.size() && space > pos) end = space;
        if (end == pos) end = i;
        lines.push_back(s.substr(pos, end - pos));
        pos = end;
        while (pos < s.size() && s[pos] == ' ') pos++;
    }
    return lines;
}

// ---- Drawing
void Canvas::clip(Rect r) {
    unclip();
    if (!cut(r)) r = {0, 0, 0, 0};
    clip_ = r;
}

bool Canvas::cut(Rect& r) const {
    int x1 = std::min(r.x + r.w, clip_.x + clip_.w), y1 = std::min(r.y + r.h, clip_.y + clip_.h);
    r.x = std::max(r.x, clip_.x);
    r.y = std::max(r.y, clip_.y);
    r.w = x1 - r.x;
    r.h = y1 - r.y;
    return r.w > 0 && r.h > 0;
}

void Canvas::column(int x, int y0, int y1, Color c) {
    if (x < clip_.x || x >= clip_.x + clip_.w) return;
    y0 = std::max(y0, clip_.y);
    y1 = std::min(y1, clip_.y + clip_.h);
    if (y0 >= y1) return;
    uint8_t* p = at(x, y1 - 1);
    for (int y = y0; y < y1; y++, p += 3) {
        p[0] = c.b;
        p[1] = c.g;
        p[2] = c.r;
    }
}

void Canvas::fill(Rect r, Color c) {
    if (!cut(r)) return;
    column(r.x, r.y, r.y + r.h, c);
    const uint8_t* first = at(r.x, r.y + r.h - 1);
    for (int x = r.x + 1; x < r.x + r.w; x++) memcpy(at(x, r.y + r.h - 1), first, r.h * 3);
}

static inline void mix(uint8_t* p, Color c, int a) {
    p[0] += ((c.b - p[0]) * a) >> 8;
    p[1] += ((c.g - p[1]) * a) >> 8;
    p[2] += ((c.r - p[2]) * a) >> 8;
}

void Canvas::blend(Rect r, Color c, int alpha) {
    if (!cut(r)) return;
    for (int x = r.x; x < r.x + r.w; x++) {
        uint8_t* p = at(x, r.y + r.h - 1);
        for (int i = 0; i < r.h; i++, p += 3) mix(p, c, alpha);
    }
}

static inline void put565(uint8_t* p, uint16_t v) {
    int r = v >> 11, g = v >> 5 & 63, b = v & 31;
    p[0] = (uint8_t)(b << 3 | b >> 2);
    p[1] = (uint8_t)(g << 2 | g >> 4);
    p[2] = (uint8_t)(r << 3 | r >> 2);
}

void Canvas::image(int x, int y, int w, int h, const uint16_t* px) {
    Rect r = {x, y, w, h};
    if (!cut(r)) return;
    for (int cx = r.x; cx < r.x + r.w; cx++) {
        uint8_t* p = at(cx, r.y);
        const uint16_t* s = px + (r.y - y) * w + cx - x;
        for (int i = 0; i < r.h; i++, p -= 3, s += w) put565(p, *s);
    }
}

void Canvas::text(const Font& f, int x, int y, const std::string& s, Color c) {
    for (size_t i = 0; i < s.size();) {
        const Glyph& g = glyphFor(f, nextCode(s, i));
        Rect r = {x + g.x, y + g.y, g.w, g.h};
        int gx = r.x, gy = r.y, stride = (g.w + 1) / 2;
        if (cut(r)) {
            const uint8_t* bits = f.bits + g.offset;
            for (int cy = r.y; cy < r.y + r.h; cy++)
                for (int cx = r.x; cx < r.x + r.w; cx++) {
                    int col = cx - gx, b = bits[(cy - gy) * stride + col / 2];
                    int a = col & 1 ? b & 15 : b >> 4;
                    if (a) mix(at(cx, cy), c, a * 17 + 1);
                }
        }
        x += g.advance;
    }
}

void Canvas::dot(int cx, int cy, int size, Color c) {
    static uint8_t mask[9][9][9];
    static bool made = false;
    if (!made) {
        made = true;
        for (int s = 0; s <= 8; s++)
            for (int y = 0; y < 9; y++)
                for (int x = 0; x < 9; x++) {
                    float d = sqrtf((float)((x - 4) * (x - 4) + (y - 4) * (y - 4)));
                    float a = s * 0.5f - d + 0.5f;
                    mask[s][y][x] = s == 0 || a <= 0 ? 0 : a >= 1 ? 255 : (uint8_t)(a * 255);
                }
    }
    Rect r = {cx - 4, cy - 4, 9, 9};
    if (size <= 0 || !cut(r)) return;
    if (size > 8) size = 8;
    for (int x = r.x; x < r.x + r.w; x++)
        for (int y = r.y; y < r.y + r.h; y++) {
            int a = mask[size][y - cy + 4][x - cx + 4];
            if (a) mix(at(x, y), c, a + 1);
        }
}

void Canvas::halftone(Rect r, Color c) {
    Rect old = clip_, area = r;
    if (!cut(area)) return;
    clip_ = area;
    for (int row = 0; w_ && row * 5 < r.h + 5; row++)
        for (int x = row & 1 ? 5 : 0; x < r.w + 5; x += 10) {
            int y = row * 5;
            dot(r.x + x, r.y + y, (x + y) * 8 / (r.w + r.h), c);
        }
    clip_ = old;
}

void Canvas::slantImage(int edge, int w, int h, const uint16_t* px) {
    for (int x = 0; x < std::min(w, w_) && x < edge; x++) {
        int rows = std::min(h, (edge - x) * 10);
        uint8_t* p = at(x, 0);
        const uint16_t* s = px + x;
        for (int y = 0; y < rows; y++, p -= 3, s += w) put565(p, *s);
    }
}

void Canvas::slantFill(int from, int to, Color c) {
    for (int x = std::max(0, from - 24); x < to && x < w_; x++)
        column(x, std::max(0, (from - x) * 10), std::min(240, (to - x) * 10), c);
}

void Canvas::sheet(int y, int rise, Color c) {
    for (int x = 0; x < w_; x++) column(x, y - x * rise / w_, 240, c);
}
