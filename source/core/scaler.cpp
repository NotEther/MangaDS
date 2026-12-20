#include "scaler.h"
#include <algorithm>

RowScaler::Axis RowScaler::makeAxis(int src, int dst) {
    Axis a;
    if (dst > src) {  // enlarging: two neighbours each
        for (int i = 0; i < dst; i++) {
            int64_t pos = ((int64_t)(2 * i + 1) * src * 256) / (2 * dst) - 128;  // in 1/256 pixels
            if (pos < 0) pos = 0;
            int first = (int)(pos >> 8), w = (int)(pos & 255);
            if (first >= src - 1) { first = src - 1; w = 0; }
            a.first.push_back(first);
            a.start.push_back((int)a.weight.size());
            a.weight.push_back((uint16_t)(256 - w));
            if (w) a.weight.push_back((uint16_t)w);
        }
        a.start.push_back((int)a.weight.size());
        return a;
    }
    for (int i = 0; i < dst; i++) {
        // Output i covers source range [i*src/dst, (i+1)*src/dst), in units of 1/dst.
        int64_t lo = (int64_t)i * src, hi = lo + src;
        int first = (int)(lo / dst), last = (int)((hi - 1) / dst);
        a.first.push_back(first);
        a.start.push_back((int)a.weight.size());
        int prev = 0;
        for (int s = first; s <= last; s++) {
            int64_t covered = std::min<int64_t>(hi, (int64_t)(s + 1) * dst) - lo;
            int cum = (int)((covered * 256 + src / 2) / src);
            a.weight.push_back((uint16_t)(cum - prev));
            prev = cum;
        }
    }
    a.start.push_back((int)a.weight.size());
    return a;
}

RowScaler::RowScaler(int srcW, int srcH, int channels, Bitmap& out)
    : srcH_(srcH), ch_(channels), out_(out), x_(makeAxis(srcW, out.w)),
      y_(makeAxis(srcH, out.h)), line_(out.w * channels), acc_(out.w * channels, 0) {
    if (out.h > srcH) prev_.resize(line_.size());
    out.rgb.assign((size_t)out.w * out.h * 3, 0);
}

void RowScaler::addRow(const uint8_t* row) {
    if (srcY_ >= srcH_) return;
    for (int i = 0; i < out_.w; i++) {
        const uint16_t* w = &x_.weight[x_.start[i]];
        int n = x_.start[i + 1] - x_.start[i];
        const uint8_t* s = row + x_.first[i] * ch_;
        if (ch_ == 1) {
            uint32_t v = 0;
            for (int k = 0; k < n; k++) v += s[k] * w[k];
            line_[i] = (uint16_t)v;
        } else {
            uint32_t rb = 0, g = 0;  // each sum is at most 255 * 256, so two fit in one word
            for (int k = 0; k < n; k++, s += 3) {
                const uint32_t f = w[k];
                rb += (s[0] | (uint32_t)s[2] << 16) * f;
                g += s[1] * f;
            }
            line_[i * 3] = (uint16_t)rb;
            line_[i * 3 + 1] = (uint16_t)g;
            line_[i * 3 + 2] = (uint16_t)(rb >> 16);
        }
    }
    if (!prev_.empty()) {  // enlarging: each output row mixes this source row with the one before
        for (; dstY_ < out_.h; dstY_++) {
            int s0 = y_.start[dstY_], n = y_.start[dstY_ + 1] - s0;
            if (y_.first[dstY_] + n - 1 != srcY_) break;
            uint32_t a = n == 2 ? y_.weight[s0] : 0, b = 256 - a;
            for (size_t i = 0; i < acc_.size(); i++) acc_[i] = prev_[i] * a + line_[i] * b;
            emit();
        }
        prev_.swap(line_);
        srcY_++;
        return;
    }
    // A source row can finish one output row and begin the next.
    while (dstY_ < out_.h && y_.first[dstY_] <= srcY_) {
        int k = srcY_ - y_.first[dstY_], n = y_.start[dstY_ + 1] - y_.start[dstY_];
        uint32_t w = y_.weight[y_.start[dstY_] + k];
        for (size_t i = 0; i < acc_.size(); i++) acc_[i] += line_[i] * w;
        if (k + 1 < n) break;
        emit();
        std::fill(acc_.begin(), acc_.end(), 0);
        dstY_++;
    }
    srcY_++;
}

void RowScaler::emit() {
    uint8_t* d = &out_.rgb[out_.at(0, dstY_)];
    const ptrdiff_t step = out_.order == Order::Upright ? (ptrdiff_t)out_.h * 3 : 3;
    const int r = out_.order == Order::Rgb ? 0 : 2, b = 2 - r;
    for (int i = 0; i < out_.w; i++, d += step) {
        const uint32_t* a = &acc_[i * ch_];
        d[r] = (uint8_t)((a[0] + 32768) >> 16);
        d[1] = (uint8_t)((a[ch_ == 3 ? 1 : 0] + 32768) >> 16);
        d[b] = (uint8_t)((a[ch_ == 3 ? 2 : 0] + 32768) >> 16);
    }
}
