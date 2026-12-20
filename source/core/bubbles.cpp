#include "bubbles.h"
#include <algorithm>
#include <cstdlib>

void Bubbles::load(const Bitmap& page) {
    const int single = page.w > page.h ? page.w / 2 : page.w;
    k_ = std::max(1, (single + 300) / 600);
    page_ = single / k_;
    w_ = page.w / k_;
    h_ = page.h / k_;
    room_.assign((size_t)w_ * h_, 0);
    seen_.assign(room_.size(), 0);
    round_ = 0;
    if (page.rgb.empty()) return;
    // The darkest pixel of each block counts, so thin outlines stay closed.
    for (int x = 0; x < w_; x++)
        for (int y = 0; y < h_; y++) {
            int lo = 255;
            for (int i = 0; i < k_; i++)
                for (int j = 0; j < k_; j++) lo = std::min<int>(lo, page.rgb[page.at(x * k_ + i, y * k_ + j) + 1]);
            room_[(size_t)y * w_ + x] = lo > 165 ? 3 : 0;
        }
    auto near = [this](int x, int y, int dx, int dy) {
        x += dx;
        y += dy;
        return x < 0 || y < 0 || x >= w_ || y >= h_ ? 3 : room_[(size_t)y * w_ + x] + 1;
    };
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++) {
            uint8_t& p = room_[(size_t)y * w_ + x];
            if (p) p = (uint8_t)std::min({(int)p, near(x, y, -1, 0), near(x, y, 0, -1), near(x, y, -1, -1), near(x, y, 1, -1)});
        }
    for (int y = h_ - 1; y >= 0; y--)
        for (int x = w_ - 1; x >= 0; x--) {
            uint8_t& p = room_[(size_t)y * w_ + x];
            if (p) p = (uint8_t)std::min({(int)p, near(x, y, 1, 0), near(x, y, 0, 1), near(x, y, 1, 1), near(x, y, -1, 1)});
        }
}

// Spreads over the white area around seed. A larger gap doesn't slip through small breaks in
// the outline. True if what it fills looks like a bubble with lettering in it.
bool Bubbles::flood(int seed, int gap, Box& out) {
    const size_t most = (size_t)page_ * page_ * 3 / 16;
    size_t area = 0;
    int x0 = w_, x1 = 0, y0 = h_, y1 = 0;
    left_.assign(h_, w_);
    right_.assign(h_, -1);
    todo_.assign(1, seed);
    seen_[seed] = round_;
    while (!todo_.empty()) {
        const int at = todo_.back(), x = at % w_, y = at / w_;
        todo_.pop_back();
        if (++area > most) return false;
        left_[y] = std::min(left_[y], x);
        right_[y] = std::max(right_[y], x);
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
        const int next[4] = {x > 0 ? at - 1 : at, x + 1 < w_ ? at + 1 : at, y > 0 ? at - w_ : at,
                             y + 1 < h_ ? at + w_ : at};
        for (int n : next) {
            if (room_[n] <= gap || seen_[n] == round_) continue;
            if (seen_[n] >= first_) return false;  // part of an area that was already refused
            seen_[n] = round_;
            todo_.push_back(n);
        }
    }
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    if (bw < page_ / 25 || bh < page_ / 30 || bw > page_ * 6 / 10 || bh > page_ * 65 / 100) return false;
    int inside = 0, ink = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = left_[y]; x <= right_[y]; x++, inside++) ink += !room_[(size_t)y * w_ + x];
    if (inside * 100 < bw * bh * 55 || ink * 100 < inside * 4 || ink * 100 > inside * 60) return false;
    const int pad = gap + 2;
    x0 = std::max(0, x0 - pad);
    y0 = std::max(0, y0 - pad);
    out = {x0 * k_, y0 * k_, (std::min(w_, x1 + 1 + pad) - x0) * k_, (std::min(h_, y1 + 1 + pad) - y0) * k_};
    return true;
}

bool Bubbles::find(int px, int py, Box& out) {
    const int cx = px / k_, cy = py / k_;
    for (int gap = 0; gap < 3; gap++) {
        if (round_ > 65000) {
            std::fill(seen_.begin(), seen_.end(), 0);
            round_ = 0;
        }
        first_ = round_ + 1;
        // The point may be on a letter, so nearby white counts too.
        for (int r = 0; r <= 15; r += 3)
            for (int dy = -r; dy <= r; dy += 3)
                for (int dx = -r; dx <= r; dx += std::abs(dy) == r ? 3 : std::max(3, 2 * r)) {
                    const int x = cx + dx, y = cy + dy;
                    if (x < 0 || y < 0 || x >= w_ || y >= h_) continue;
                    const int at = y * w_ + x;
                    if (room_[at] <= gap || seen_[at] >= first_) continue;
                    round_++;
                    if (flood(at, gap, out)) return true;
                }
    }
    return false;
}
