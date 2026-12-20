#include "panels.h"
#include "view.h"
#include <algorithm>
#include <cmath>

namespace {
struct Finder {
    int w, h, minW, minH;
    bool ltr;
    std::vector<uint8_t> ink;  // 1 where a pixel differs from the paper
    std::vector<Box> out;

    int count(const Box& b, bool row, int i) const {
        int n = 0;
        if (row) for (int x = 0; x < b.w; x++) n += ink[(b.y + i) * w + b.x + x];
        else for (int y = 0; y < b.h; y++) n += ink[(b.y + y) * w + b.x + i];
        return n;
    }
    // Even a thin panel border puts ink at both ends of a line, so one speck is still paper.
    bool empty(const Box& b, bool row, int i) const { return count(b, row, i) <= 1; }

    Box trim(Box b) const {
        while (b.h > 0 && empty(b, true, 0)) { b.y++; b.h--; }
        while (b.h > 0 && empty(b, true, b.h - 1)) b.h--;
        while (b.w > 0 && empty(b, false, 0)) { b.x++; b.w--; }
        while (b.w > 0 && empty(b, false, b.w - 1)) b.w--;
        return b;
    }

    // Cuts along every empty band. Pieces too small for a panel join their neighbour.
    std::vector<Box> cut(const Box& b, bool rows) const {
        int size = rows ? b.h : b.w, least = rows ? minH : minW, from = 0, gap = 0;
        std::vector<int> cuts;
        for (int i = 0; i < size; i++) {
            if (empty(b, rows, i)) { gap++; continue; }
            if (gap >= 3 && i - gap - from >= least && size - i >= least) {
                cuts.push_back(i - gap / 2);
                from = i;
            }
            gap = 0;
        }
        cuts.push_back(size);
        std::vector<Box> parts;
        int at = 0;
        for (int c : cuts) {
            parts.push_back(rows ? Box{b.x, b.y + at, b.w, c - at} : Box{b.x + at, b.y, c - at, b.h});
            at = c;
        }
        return parts;
    }

    void split(Box b, int depth) {
        b = trim(b);
        if (b.w < minW / 2 || b.h < minH / 2) return;
        for (bool rows : {true, false}) {
            std::vector<Box> parts = depth < 8 ? cut(b, rows) : std::vector<Box>();
            if (parts.size() < 2) continue;
            if (!rows && !ltr) std::reverse(parts.begin(), parts.end());
            for (auto& p : parts) split(p, depth + 1);
            return;
        }
        out.push_back(b);
    }
};
}  // namespace

std::vector<Box> findPanels(const Bitmap& page, bool ltr) {
    const std::vector<Box> whole = {{0, 0, page.w, page.h}};
    if (page.rgb.empty()) return whole;
    Finder f;
    const int k = std::max(1, page.w / 400);
    f.w = page.w / k;
    f.h = page.h / k;
    f.ltr = ltr;
    f.minW = f.w / 8;
    f.minH = f.h / 12;
    if (f.w < 40 || f.h < 40) return whole;

    // Shrink to gray, keeping the darkest and the lightest pixel of each block so that
    // thin borders survive on either paper colour.
    std::vector<uint8_t> dark(f.w * f.h), light(f.w * f.h);
    for (int x = 0; x < f.w; x++)
        for (int y = 0; y < f.h; y++) {
            int lo = 255, hi = 0;
            for (int i = 0; i < k * k; i++) {
                int g = page.rgb[page.at(x * k + i % k, y * k + i / k) + 1];
                lo = std::min(lo, g);
                hi = std::max(hi, g);
            }
            dark[y * f.w + x] = (uint8_t)lo;
            light[y * f.w + x] = (uint8_t)hi;
        }
    // The page margin shows whether the paper is white or black.
    int bright = 0, total = 0;
    for (int y = 0; y < f.h; y += 2)
        for (int x : {1, 2, f.w - 3, f.w - 2}) { bright += dark[y * f.w + x] > 190; total++; }
    for (int x = 0; x < f.w; x += 2)
        for (int y : {1, 2, f.h - 3, f.h - 2}) { bright += dark[y * f.w + x] > 190; total++; }
    const bool white = bright * 5 >= total * 2;
    f.ink.resize(f.w * f.h);
    for (size_t i = 0; i < f.ink.size(); i++) f.ink[i] = white ? dark[i] < 170 : light[i] > 85;

    f.split({0, 0, f.w, f.h}, 0);
    int64_t area = 0;
    for (auto& b : f.out) area += (int64_t)b.w * b.h;
    if (f.out.empty() || f.out.size() > 14 || area * 3 < (int64_t)f.w * f.h) return whole;
    for (auto& b : f.out) b = {b.x * k, b.y * k, b.w * k, b.h * k};
    return f.out;
}

std::vector<Stop> makeStops(const std::vector<Box>& panels, int pageW, int pageH, bool ltr) {
    std::vector<Stop> out;
    // Never smaller than a page as wide as the top screen, and not enlarged into mush.
    const float least = (float)kTopW * (pageW > pageH ? 2 : 1) / pageW;
    const float most = least * 2.2f;
    const int pad = pageW / 100;
    for (Box b : panels) {
        int x1 = std::min(pageW, b.x + b.w + pad), y1 = std::min(pageH, b.y + b.h + pad);
        b.x = std::max(0, b.x - pad);
        b.y = std::max(0, b.y - pad);
        b.w = x1 - b.x;
        b.h = y1 - b.y;
        float s = std::min((float)kTopW / b.w, (float)kScreenH / b.h);
        s = std::min(std::max(s, least), most);
        const float seeW = kTopW / s, seeH = kScreenH / s;
        int nx = b.w > seeW * 1.02f ? (int)ceilf((b.w - seeW) / (seeW * 0.85f)) + 1 : 1;
        int ny = b.h > seeH * 1.02f ? (int)ceilf((b.h - seeH) / (seeH * 0.85f)) + 1 : 1;
        for (int j = 0; j < ny; j++)
            for (int i = 0; i < nx; i++) {
                int col = ltr ? i : nx - 1 - i;
                float x = nx == 1 ? b.x + (b.w - seeW) / 2 : b.x + (b.w - seeW) * col / (nx - 1);
                float y = ny == 1 ? b.y + (b.h - seeH) / 2 : b.y + (b.h - seeH) * j / (ny - 1);
                out.push_back({{(int)x, (int)y, (int)seeW, (int)seeH}, s});
            }
    }
    return out;
}
