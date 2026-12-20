// Runs a real CBZ through the reader core on the PC.
// Usage: check_cbz FILE [PREVIEW_DIR PAGE...]   (previews show the panels found)
//        check_cbz --shrink FILE WIDTH QUALITY  (writes a small copy next to it)
#include "../source/core/cbz.h"
#include "../source/core/image.h"
#include "../source/core/panels.h"
#include "../source/core/shrink.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

// The page with its panels outlined in red and the camera stops in blue, numbered by thickness.
static void preview(const std::string& path, Bitmap b) {
    auto frame = [&](Box r, int c, int t) {
        for (int x = r.x; x < r.x + r.w; x++)
            for (int y = r.y; y < r.y + r.h; y++)
                if ((x < r.x + t || x >= r.x + r.w - t || y < r.y + t || y >= r.y + r.h - t) && x >= 0 && y >= 0 && x < b.w && y < b.h)
                    for (int k = 0; k < 3; k++) b.rgb[b.at(x, y) + k] = k == c ? 255 : 0;
    };
    std::vector<Box> all = findPanels(b, false);
    std::vector<Stop> stops = makeStops(all, b.w, b.h, false);
    for (auto& s : stops) frame(s.area, 0, 2);
    for (size_t i = 0; i < all.size(); i++) {
        frame(all[i], 2, 5);
        for (size_t k = 0; k <= i; k++) frame({all[i].x + 12 + (int)k * 14, all[i].y + 12, 9, 26}, 2, 9);  // i+1 bars
    }
    printf("%s: %zu panels, %zu stops\n", path.c_str(), all.size(), stops.size());
    if (FILE* f = fopen(path.c_str(), "wb")) {
        fprintf(f, "P6 %d %d 255\n", b.w, b.h);
        for (int y = 0; y < b.h; y++)
            for (int x = 0; x < b.w; x++)
                for (int c = 2; c >= 0; c--) fputc(b.rgb[b.at(x, y) + c], f);
        fclose(f);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (argc == 5 && !strcmp(argv[1], "--shrink")) {
        ShrinkProgress pr;
        ShrinkOptions opt;
        opt.width = atoi(argv[3]);
        opt.quality = atoi(argv[4]);
        auto t = std::chrono::steady_clock::now();
        ShrinkResult r = shrinkCbz(argv[2], opt, 1ull << 31, pr);
        printf("width %d quality %d: %u KB -> %u KB, %.1f s on this PC %s\n", opt.width, opt.quality, (unsigned)(r.before / 1024),
               (unsigned)(r.after / 1024),
               std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(), r.note.c_str());
        return r.newPath.empty();
    }
    Cbz z;
    std::string err;
    if (!z.open(argv[1], err)) { printf("OPEN FAILED: %s\n", err.c_str()); return 1; }
    printf("%zu pages, first %s, last %s\n", z.pageCount(), z.pageName(0).c_str(),
           z.pageName(z.pageCount() - 1).c_str());
    std::map<std::string, int> kinds;
    int bad = 0;
    size_t most = 0, total = 0;
    for (size_t i = 0; i < z.pageCount(); i++) {
        std::vector<uint8_t> d; Bitmap b; ImageInfo info; err.clear();
        auto t = std::chrono::steady_clock::now();
        bool ok = z.readPage(i, d, err) && decodeImage(d, {Target::Width, 800, 0, Order::Upright}, b, info, err);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
        most = std::max(most, d.size()); total += d.size();
        char key[64];
        snprintf(key, sizeof key, "%s %dx%d", info.kind, info.srcW, info.srcH);
        kinds[key]++;
        if (!ok) { bad++; printf("BAD page %zu (%s): %s\n", i + 1, z.pageName(i).c_str(), err.c_str()); continue; }
        for (int a = 3; a < argc; a++)
            if ((size_t)atoi(argv[a]) == i + 1) {
                std::string o = std::string(argv[2]) + "/page" + argv[a];
                preview(o + ".ppm", b);
                printf("preview page %zu: %s, %.0f ms on this PC\n", i + 1, key, ms);
            }
    }
    for (auto& k : kinds) printf("%4d x %s\n", k.second, k.first.c_str());
    printf("bad %d, largest page %zu KB, average %zu KB\n", bad, most / 1024, total / z.pageCount() / 1024);
    return bad != 0;
}
