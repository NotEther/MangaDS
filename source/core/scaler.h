#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// Rgb: rows of RGB, for further processing.
// Upright / Sideways: BGR already in the screens' own memory order, so drawing is a plain copy.
// The screens store columns bottom to top. With the console turned clockwise, one such column
// is one row of the page.
enum class Order : uint8_t { Rgb, Upright, Sideways };

struct Bitmap {
    int w = 0, h = 0;
    Order order = Order::Rgb;
    std::vector<uint8_t> rgb;  // w*h*3
    size_t at(int x, int y) const {
        return (order == Order::Upright ? (size_t)x * h + h - 1 - y : (size_t)y * w + x) * 3;
    }
    // Screen-order view of the pixels: lines() runs of length() pixels.
    int lines() const { return order == Order::Upright ? w : h; }
    int length() const { return order == Order::Upright ? h : w; }
};

// Scaler fed one source row at a time, so a full-size page is never held in memory.
// Shrinking averages the covered area, which keeps thin lettering from dropping out;
// enlarging blends neighbouring pixels.
class RowScaler {
public:
    RowScaler(int srcW, int srcH, int channels, Bitmap& out);  // out.w/h/order already set
    void addRow(const uint8_t* row);

private:
    struct Axis {
        std::vector<int> first, start;   // per output: first source index, offset into weight
        std::vector<uint16_t> weight;    // weights per output sum to 256
    };
    static Axis makeAxis(int src, int dst);
    void emit();
    int srcH_, ch_, srcY_ = 0, dstY_ = 0;
    Bitmap& out_;
    Axis x_, y_;
    std::vector<uint16_t> line_, prev_;
    std::vector<uint32_t> acc_;
};
