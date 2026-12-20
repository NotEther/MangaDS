#include "view.h"
#include <algorithm>
#include <cstring>

void drawPlace(uint8_t* fb, bool top, bool wide, const Place& p) {
    const Bitmap& b = *p.image;
    if (b.rgb.empty() || p.du <= 0 || p.dv <= 0) return;
    const int dense = wide ? 2 : 1, lines = b.lines(), length = b.length();
    const int from = (p.u - (top ? 0 : (kTopW - kBottomW) / 2)) * dense, count = p.du * dense;
    const int v = p.v - (top ? kScreenH : 0);
    const int l0 = std::max(0, from), l1 = std::min((top ? kTopW : kBottomW) * dense, from + count);
    const int v0 = std::max(0, v), v1 = std::min(kScreenH, v + p.dv);
    if (v0 >= v1) return;
    for (int l = l0; l < l1; l++) {
        int line = (int)((int64_t)(l - from) * lines / count);
        const uint8_t* s = &b.rgb[(size_t)line * length * 3];
        uint8_t* d = fb + ((size_t)l * kScreenH + v0) * 3;
        if (length != p.dv) {  // only while the right size is still loading
            for (int i = v0; i < v1; i++, d += 3)
                memcpy(d, s + (int64_t)(i - v) * length / p.dv * 3, 3);
        } else if (lines == count * 2) {  // an 800px page on a 400px or 320px screen
            const uint8_t *a = s + (v0 - v) * 3, *c = a + length * 3;
            for (int i = (v1 - v0) * 3; i > 0; i--) *d++ = (uint8_t)((*a++ + *c++ + 1) >> 1);
        } else {
            memcpy(d, s + (v0 - v) * 3, (v1 - v0) * 3);
        }
    }
}

void drawCamera(uint8_t* fb, bool wide, const Bitmap& b, float cx, float cy, float scale) {
    const int columns = wide ? kTopW * 2 : kTopW;
    if (b.rgb.empty() || b.order == Order::Rgb || scale <= 0) {
        memset(fb, 0, (size_t)columns * kScreenH * 3);
        return;
    }
    // Positions carry 16 bits of fraction, blending uses 8. Everything that depends only on the
    // row is worked out once, outside the pixel loop.
    const bool up = b.order == Order::Upright;
    const int lines = b.lines(), length = b.length();
    const float pitch = 1 / scale, line = up ? cx : cy, across = up ? b.h - cy : cx;
    const int stepX = (int)(pitch * 65536 / (wide ? 2 : 1)), stepV = (int)(pitch * 65536);
    int64_t x = (int64_t)((line - 200 * pitch) * 65536) + stepX / 2 - 32768;
    int64_t v = (int64_t)((across - 120 * pitch) * 65536) + stepV / 2 - 32768;
    const int64_t xEnd = ((int64_t)lines - 1) << 16, vEnd = ((int64_t)length - 1) << 16;
    struct Row {
        int offset, next, f;
    } rows[kScreenH];
    int i0 = 0, i1 = 0;
    for (int i = 0; i < kScreenH; i++, v += stepV) {
        if (v < -32768) { i0 = i1 = i + 1; continue; }
        if (v > vEnd + 32768) break;
        int vv = (int)std::min(std::max<int64_t>(v, 0), vEnd), at = vv >> 16;
        rows[i] = {at * 3, at + 1 < length ? 3 : 0, vv >> 8 & 255};
        i1 = i + 1;
    }
    for (int l = 0; l < columns; l++, x += stepX, fb += kScreenH * 3) {
        if (x < -32768 || x > xEnd + 32768 || i0 >= i1) {
            memset(fb, 0, kScreenH * 3);
            continue;
        }
        memset(fb, 0, i0 * 3);
        memset(fb + i1 * 3, 0, (kScreenH - i1) * 3);
        const int64_t xx = std::min(std::max<int64_t>(x, 0), xEnd);
        const int col = (int)(xx >> 16);
        const uint32_t fx = (uint32_t)(xx >> 8 & 255);
        const uint8_t* a = &b.rgb[(size_t)col * length * 3];
        const ptrdiff_t side = col + 1 < lines ? (ptrdiff_t)length * 3 : 0;
        uint8_t* d = fb + i0 * 3;
        for (int i = i0; i < i1; i++, d += 3) {
            const Row r = rows[i];
            const uint8_t *p = a + r.offset, *q = p + side;
            // Four weights that add up to 256; blue and red share each multiplication.
            const uint32_t w3 = (fx * r.f + 128) >> 8, w2 = fx - w3, w1 = r.f - w3, w0 = 256 - fx - w1;
            const uint8_t *p1 = p + r.next, *q1 = q + r.next;
            uint32_t br = (p[0] | (uint32_t)p[2] << 16) * w0 + (p1[0] | (uint32_t)p1[2] << 16) * w1 +
                          (q[0] | (uint32_t)q[2] << 16) * w2 + (q1[0] | (uint32_t)q1[2] << 16) * w3;
            uint32_t g = p[1] * w0 + p1[1] * w1 + q[1] * w2 + q1[1] * w3;
            d[0] = (uint8_t)(br >> 8);
            d[1] = (uint8_t)(g >> 8);
            d[2] = (uint8_t)(br >> 24);
        }
    }
}

void drawPlaces(uint8_t* fb, bool top, bool wide, const std::vector<Place>& places) {
    const int dense = wide ? 2 : 1, lines = (top ? kTopW : kBottomW) * dense, shift = top ? 0 : (kTopW - kBottomW) / 2;
    for (int l = 0; l < lines; l++) {
        // The part covered by the picture that fills most of this line stays untouched.
        int v0 = 0, v1 = 0;
        for (const Place& p : places) {
            int from = (p.u - shift) * dense;
            if (l < from || l >= from + p.du * dense || p.image->rgb.empty()) continue;
            int a = std::max(0, p.v - (top ? kScreenH : 0)), b = std::min(kScreenH, p.v - (top ? kScreenH : 0) + p.dv);
            if (b - a > v1 - v0) { v0 = a; v1 = b; }
        }
        uint8_t* d = fb + (size_t)l * kScreenH * 3;
        memset(d, 0, v0 * 3);
        memset(d + v1 * 3, 0, (kScreenH - v1) * 3);
    }
    for (const Place& p : places) drawPlace(fb, top, wide, p);
}

void shrinkTo(const Bitmap& from, int w, int h, Bitmap& out) {
    // Memory lines are simply rows to the scaler, so this works on them directly.
    const bool up = from.order == Order::Upright;
    Bitmap turned;
    turned.w = up ? h : w;
    turned.h = up ? w : h;
    turned.order = Order::Rgb;  // keeps the bytes of each pixel in place
    RowScaler s(from.length(), from.lines(), 3, turned);
    for (int l = 0; l < from.lines(); l++) s.addRow(&from.rgb[(size_t)l * from.length() * 3]);
    out.w = w;
    out.h = h;
    out.order = from.order;
    out.rgb.swap(turned.rgb);
}
