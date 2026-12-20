// PC tests for source/core. Usage: test_core SAMPLE_DIR [PREVIEW_DIR]
#include "../source/core/bubbles.h"
#include "../source/core/limits.h"
#include "../source/core/cbz.h"
#include "../source/core/image.h"
#include "../source/core/library.h"
#include "../source/core/natsort.h"
#include "../source/core/panels.h"
#include "../source/core/shrink.h"
#include "../source/core/spreads.h"
#include "../source/core/synth.h"
#include "../source/core/view.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static int failed = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::string dir = argv[1], err;
    {   // Bubbles: an outline is found from anywhere inside, also with a small break in it.
        for (Order order : {Order::Upright, Order::Sideways}) {
            Bitmap b;
            b.w = 600; b.h = 900; b.order = order;
            b.rgb.assign(600 * 900 * 3, 255);
            auto ink = [&](int x, int y) { for (int i = 0; i < 3; i++) b.rgb[b.at(x, y) + i] = 0; };
            for (int y = 0; y < 900; y++)
                for (int x = 0; x < 600; x++) {
                    float ex = (x - 200) / 90.f, ey = (y - 300) / 60.f, r = ex * ex + ey * ey;
                    if (r > 0.94f && r < 1.06f && !(x > 285 && abs(y - 300) < 2)) ink(x, y);
                    if (abs(x - 200) < 50 && abs(y - 300) < 20 && x % 12 < 5 && y % 14 < 9) ink(x, y);
                }
            Bubbles f;
            f.load(b);
            Box o = {};
            for (int x : {150, 200, 260}) {
                CHECK(f.find(x, 300, o) || (printf("at %d\n", x), false));
                CHECK(abs(o.x - 110) < 10 && abs(o.y - 240) < 10 && abs(o.w - 180) < 16 && abs(o.h - 120) < 16);
            }
            CHECK(!f.find(450, 700, o) && !f.find(-50, 2000, o));  // empty paper, and off the page
        }
        Bubbles none;
        Box o;
        none.load(Bitmap());
        CHECK(!none.find(0, 0, o));
    }
    {   // On older consoles a page that can't fit is refused with a message, the rest still work.
        Cbz z;
        std::string e;
        CHECK(z.open(dir + "/sample.cbz", e));
        memoryLimits = kSmallMemory;
        for (size_t i = 0; i < 8; i++) {
            std::vector<uint8_t> d;
            Bitmap b;
            ImageInfo info;
            e.clear();
            bool ok = z.readPage(i, d, e) && decodeImage(d, {Target::Width, 640, 0, Order::Upright, 1}, b, info, e);
            CHECK(ok && b.rgb.size() <= kSmallMemory.screen);
        }
        memoryLimits.decode = 4u << 20;
        std::vector<uint8_t> d, r;
        Bitmap b;
        ImageInfo info;
        CHECK(z.readPage(7, d, e) && !decodeImage(d, {Target::Width, 320, 0}, b, info, e));  // progressive
        CHECK(e == "Page is too big for this console" && !repackJpeg(d, r));
        CHECK(z.readPage(0, d, e) && decodeImage(d, {Target::Width, 320, 0}, b, info, e));
        memoryLimits.file = 1000;
        CHECK(!z.readPage(0, d, e) && e == "Page is too big for this console");
        memoryLimits = kLargeMemory;
        freeMemory = [] { return (size_t)(4u << 20) + 1000; };  // the console is short of memory right now
        CHECK(!z.readPage(0, d, e) && e == "Not enough free memory for this page");
        freeMemory = [] { return (size_t)(8u << 20); };
        CHECK(z.readPage(0, d, e) && !decodeImage(d, {Target::Width, 1200, 0}, b, info, e));
        CHECK(e == "Not enough free memory for this page");
        freeMemory = nullptr;
        CHECK(decodeImage(d, {Target::Width, 1200, 0}, b, info, e));
    }

    CHECK(naturalLess("Chapter 5", "Chapter 10"));
    CHECK(!naturalLess("Chapter 10", "Chapter 5"));
    CHECK(naturalLess("v01p002.jpg", "V1p10.jpg"));
    CHECK(!naturalLess("a", "a"));
    CHECK(naturalLess("01", "1") != naturalLess("1", "01"));
    CHECK(isPageName("a/b.JPG") && !isPageName("a/.b.jpg") && !isPageName("b.xml") && !isPageName("dir.jpg/"));

    CHECK(cleanName(" ..a/b:c?. ") == "abc" && cleanName("...").empty() && cleanName("Том 1") == "Том 1");

    // Scaling: flat colour must stay exact at any ratio, and averages must be right.
    for (int s : {1, 7, 333, 640, 1100, 2000}) {
        Bitmap b; b.w = 640; b.h = 97;
        RowScaler r(s, s, 1, b);
        std::vector<uint8_t> row(s, 255);
        for (int y = 0; y < s; y++) r.addRow(row.data());
        bool ok = true;
        for (uint8_t v : b.rgb) ok = ok && v == 255;
        CHECK(ok);
    }
    {
        Bitmap b; b.w = 1; b.h = 1;
        RowScaler r(2, 2, 3, b);
        uint8_t a[] = {0, 100, 200, 200, 100, 0};
        r.addRow(a); r.addRow(a);
        CHECK(b.rgb[0] == 100 && b.rgb[1] == 100 && b.rgb[2] == 100);
    }

    // Enlarging blends neighbours smoothly and keeps the ends.
    {
        Bitmap b; b.w = 8; b.h = 8;
        RowScaler r(2, 2, 1, b);
        uint8_t a[] = {0, 200}, c[] = {0, 200};
        r.addRow(a); r.addRow(c);
        CHECK(b.rgb[0] == 0 && b.rgb[7 * 3] == 200 && b.rgb[(7 * 8 + 7) * 3] == 200);
        for (int x = 1; x < 8; x++) CHECK(b.rgb[x * 3] >= b.rgb[x * 3 - 3]);
    }

    // Screen order: a 4 x 3 picture with a red top left and a blue bottom right corner.
    for (Order o : {Order::Upright, Order::Sideways}) {
        Bitmap b; b.w = 4; b.h = 3; b.order = o;
        RowScaler r(4, 3, 3, b);
        uint8_t px[3][12] = {};
        px[0][0] = 255;
        px[2][11] = 255;
        for (auto& row : px) r.addRow(row);
        CHECK(b.rgb[b.at(0, 0) + 2] == 255 && b.rgb[b.at(3, 2)] == 255);
        CHECK(b.lines() == (o == Order::Upright ? 4 : 3) && b.length() == (o == Order::Upright ? 3 : 4));
        std::vector<uint8_t> fb(800 * 240 * 3, 0);
        auto at = [&](int x, int y, int c) { return fb[(x * 240 + 239 - y) * 3 + c]; };
        if (o == Order::Upright) {  // top left corner of the page at the top left of the top screen
            drawPlace(fb.data(), true, false, {&b, 0, 477, 4, 3});
            CHECK(at(0, 0, 2) == 255 && at(3, 2, 0) == 255 && at(4, 2, 0) == 0);
            std::fill(fb.begin(), fb.end(), 0);
            drawPlace(fb.data(), true, true, {&b, 0, 477, 4, 3});  // stretched for 800 columns
            CHECK(at(0, 0, 2) == 255 && at(1, 0, 2) == 255 && at(2, 0, 2) == 0 && at(7, 2, 0) == 255);
            std::fill(fb.begin(), fb.end(), 0);
            drawPlace(fb.data(), false, false, {&b, 40, 239, 4, 3});  // across the hinge
            CHECK(at(0, 0, 2) == 0 && at(3, 0, 0) == 255 && at(3, 1, 0) == 0);
            drawPlace(fb.data(), false, false, {&b, -100, -100, 4, 3});  // off screen
            drawPlace(fb.data(), true, true, {&b, 398, 478, 4, 3});
        } else {  // turned clockwise: the page's top is the screen's left, its right is up
            drawPlace(fb.data(), true, false, {&b, 0, 240, 3, 4});
            CHECK(at(0, 239, 2) == 255 && at(2, 236, 0) == 255);
        }
    }
    {
        int w, h;
        targetSize({Target::Fit, 240, 320}, 1100, 1650, w, h); CHECK(w == 213 && h == 320);
        targetSize({Target::Fit, 480, 320}, 2200, 1650, w, h); CHECK(w == 427 && h == 320);
        targetSize({Target::Width, 320, 0}, 1100, 1650, w, h); CHECK(w == 320 && h == 480);
        Bitmap b; b.w = 80; b.h = 120; b.order = Order::Upright; b.rgb.assign(80 * 120 * 3, 77);
        std::vector<uint8_t> fb(800 * 240 * 3 + 1, 9);
        for (float s : {0.1f, 1.f, 3.7f, 40.f})
            for (float x : {-50.f, 0.f, 40.f, 80.f, 500.f})
                for (bool wide : {false, true}) drawCamera(fb.data(), wide, b, x, x, s);
        CHECK(fb.back() == 9);  // never writes past the screen
        drawCamera(fb.data(), false, b, 40, 60, 10);
        bool ok = true;
        for (int i = 0; i < 400 * 240 * 3; i++) ok = ok && fb[i] == 77;
        CHECK(ok);
    }

    // Page pairs: cover alone, double pictures alone, and moving the pairs by one.
    {
        std::vector<bool> wide(12, false);
        wide[6] = true;
        std::vector<Spread> a = makeSpreads(wide, {});
        CHECK(a.size() == 8 && a[0].first == -1 && a[0].second == 0 && a[1].first == 1 && a[1].second == 2);
        CHECK(a[3].first == 5 && a[3].second == -1 && a[4].whole && a[4].first == 6 && a[5].first == 7 && a[5].second == 8);
        CHECK(spreadWith(a, 2) == 1 && spreadWith(a, 6) == 4 && spreadWith(a, 11) == 7 && spreadWith(a, 99) == 7);
        CHECK(runStart(wide, 4) == 0 && runStart(wide, 9) == 7 && runStart(wide, 7) == 7);
        a = makeSpreads(wide, {0, 7});
        CHECK(a[0].first == 0 && a[0].second == 1 && a[3].whole && a[4].first == -1 && a[4].second == 7);
        for (auto& set : {std::set<int>{}, std::set<int>{0}, std::set<int>{7}}) {  // every page exactly once
            int next = 0;
            for (auto& s : makeSpreads(wide, set)) {
                if (s.first >= 0) CHECK(s.first == next++);
                if (s.second >= 0) CHECK(s.second == next++);
            }
            CHECK(next == 12);
        }
    }

    // Panels: a 2 x 2 top half over one wide panel, on white and on black paper.
    for (int paper : {255, 0}) {
        Bitmap b; b.w = 800; b.h = 1200; b.order = Order::Upright; b.rgb.assign(800 * 1200 * 3, (uint8_t)paper);
        auto box = [&](int x, int y, int w, int h) {
            for (int i = x; i < x + w; i++)
                for (int j = y; j < y + h; j++)
                    if (i < x + 4 || i >= x + w - 4 || j < y + 4 || j >= y + h - 4 || (i + j) % 40 < 8)
                        for (int c = 0; c < 3; c++) b.rgb[b.at(i, j) + c] = (uint8_t)(255 - paper);
        };
        box(40, 40, 350, 340); box(410, 40, 350, 340); box(40, 400, 350, 340); box(410, 400, 350, 340);
        box(40, 760, 720, 400);
        std::vector<Box> p = findPanels(b, false);
        CHECK(p.size() == 5 && p[0].x > 390 && p[1].x < 60 && p[2].x > 390 && p[2].y > 380 && p[4].w > 700);
        p = findPanels(b, true);
        CHECK(p.size() == 5 && p[0].x < 60 && p[1].x > 390);
        for (auto& s : makeStops(p, 800, 1200, true)) CHECK(s.scale >= 0.49f && s.scale < 1.2f);
        std::fill(b.rgb.begin(), b.rgb.end(), (uint8_t)paper);
        p = findPanels(b, false);  // nothing to find: the whole page, read in steps from the top
        std::vector<Stop> st = makeStops(p, 800, 1200, false);
        CHECK(p.size() == 1 && p[0].w == 800 && st.size() == 3 && st[0].area.y == 0 && st[2].area.y + st[2].area.h >= 1199);
    }

    // Sound: audible, never clipped, no jumps where sounds start and stop.
    {
        Synth music;
        std::vector<int16_t> wav(kRate * 60);
        for (size_t i = 0; i + 1024 <= wav.size(); i += 1024) music.render(&wav[i], 1024);
        int peak = 0;
        double sum = 0;
        for (int16_t v : wav) { peak = std::max(peak, abs(v)); sum += (double)v * v; }
        printf("music peak %d, average level %d\n", peak, (int)sqrt(sum / wav.size()));
        CHECK(peak > 6000 && peak < 31000);
        for (int i = 0; i < (int)Sfx::Count; i++) {
            std::vector<int16_t> e = Synth::effect((Sfx)i);
            int top = 0;
            for (int16_t v : e) top = std::max(top, abs(v));
            printf("sound %d: %d ms, peak %d\n", i, (int)(e.size() * 1000 / kRate), top);
            CHECK(top > 3000 && top < 31000 && abs(e[0]) < 1500 && abs(e.back()) < 500);
            if (argc > 2) wav.insert(wav.end(), e.begin(), e.end()), wav.resize(wav.size() + kRate / 2);
        }
        if (argc > 2)
            if (FILE* f = fopen((std::string(argv[2]) + "/sound.raw").c_str(), "wb")) {
                fwrite(wav.data(), 2, wav.size(), f);
                fclose(f);
            }
    }

    Cbz z;
    CHECK(!z.open(dir + "/truncated.cbz", err) && !err.empty());
    CHECK(!z.open(dir + "/notzip.cbz", err));
    CHECK(!z.open(dir + "/missing.cbz", err));
    CHECK(z.open(dir + "/sample.cbz", err));
    CHECK(z.pageCount() == 10);
    for (size_t i = 0; i < z.pageCount(); i++) {
        std::string want = "page" + std::to_string(i + 1) + ".";
        CHECK(z.pageName(i).compare(0, want.size(), want) == 0);
        std::vector<uint8_t> d; Bitmap b; ImageInfo info; err.clear();
        CHECK(z.readPage(i, d, err));
        bool ok = decodeImage(d, {Target::Width, 320, 0}, b, info, err);
        printf("%-11s %-4s %dx%d -> %dx%d %s\n", z.pageName(i).c_str(), info.kind, info.srcW,
               info.srcH, b.w, b.h, err.c_str());
        CHECK(ok == (i != 8));  // page 9 is damaged
        int pw = 0, ph = 0;
        std::vector<uint8_t> head;
        CHECK(z.peekPage(i, 2048, head) && imageSize(head, pw, ph) == ok && (!ok || (pw == info.srcW && ph == info.srcH)));
        if (!ok) { CHECK(!err.empty()); continue; }
        CHECK(b.w == 320 && b.h == (i == 5 ? 240 : i == 6 ? 553 : 480));
        CHECK(b.rgb[0] > 245);  // white paper, including the transparent PNG
        for (Order o : {Order::Upright, Order::Sideways})
            for (int dense : {1, 2}) {  // the same picture in screen order
                Bitmap u;
                CHECK(decodeImage(d, {Target::Width, 320, 0, o, dense}, u, info, err));
                CHECK(u.w == b.w * (o == Order::Upright ? dense : 1) && u.h == b.h * (o == Order::Sideways ? dense : 1));
                for (int k = 10; dense == 1 && k < 200; k += 37)
                    CHECK(u.rgb[u.at(k, k) + 2] == b.rgb[b.at(k, k)] && u.rgb[u.at(k, k)] == b.rgb[b.at(k, k) + 2]);
            }
        // Cut-off pages must never crash.
        for (size_t n : {d.size() / 2, d.size() / 10, (size_t)13}) {
            std::vector<uint8_t> cut(d.begin(), d.begin() + n);
            Bitmap t;
            decodeImage(cut, {Target::Width, 320, 0}, t, info, err);
        }
    }
    z.close();

    // Shrinking: keep both, then replace, then nothing left to do.
    {
        std::string book = dir + "/sample.cbz";
        uint64_t size = fileSize(book);
        ShrinkProgress pr;
        ShrinkOptions opt;
        ShrinkResult r = shrinkCbz(book, opt, 1u << 30, pr);
        printf("shrink: %s %u -> %u KB\n", r.note.c_str(), (unsigned)(r.before / 1024), (unsigned)(r.after / 1024));
        CHECK(r.newPath == dir + "/sample (640px 78).cbz" && r.after < size && fileSize(book) == size);
        CHECK(fileSize(r.newPath) == r.after && z.open(r.newPath, err) && z.pageCount() == 10);
        for (size_t i = 0; i < z.pageCount(); i++) {
            std::vector<uint8_t> d; Bitmap b; ImageInfo info;
            CHECK(z.readPage(i, d, err, true));
            std::string want = "page" + std::to_string(i + 1) + ".";
            CHECK(z.pageName(i).compare(0, want.size(), want) == 0);
            if (decodeImage(d, {Target::Width, 320, 0}, b, info, err)) 
                CHECK(info.srcW == (i == 5 ? 1280 : 640) || strcmp(info.kind, "JPEG"));  // kept: already tiny
        }
        std::vector<uint8_t> xml;
        CHECK(z.readInfo(xml) && xml.size() == 4);
        CHECK(shrinkCbz(r.newPath, opt, 1u << 30, pr).note == "Already small");
        // A small copy can be made smaller again, but never "better".
        ShrinkOptions less = {480, 50}, back = {800, 82}, none = {0, 0};
        ShrinkResult again = shrinkCbz(r.newPath, less, 1u << 30, pr);
        CHECK(again.newPath == dir + "/sample (480px 50).cbz" && again.after < r.after);
        CHECK(shrinkCbz(again.newPath, back, 1u << 30, pr).note == "Already small");
        CHECK(shrinkCbz(again.newPath, none, 1u << 30, pr).note == "Already small");
        ShrinkOptions bw = {0, 40, true};
        again = shrinkCbz(book, bw, 1u << 30, pr);
        CHECK(again.newPath == dir + "/sample (full px 40 bw).cbz" && again.after < size);
        z.open(again.newPath, err);
        {
            std::vector<uint8_t> d; Bitmap b; ImageInfo info;
            CHECK(z.readPage(1, d, err) && decodeImage(d, {Target::Width, 320, 0}, b, info, err) && info.srcW == 1100);
        }
        // Lossless: smaller, and every page decodes to exactly the same pixels.
        again = shrinkCbz(book, none, 1u << 30, pr);
        CHECK(again.newPath == dir + "/sample (lossless).cbz" && again.after < size);
        Cbz was;
        CHECK(was.open(book, err) && z.open(again.newPath, err) && z.pageCount() == was.pageCount());
        for (size_t i = 0; i < z.pageCount(); i++) {
            std::vector<uint8_t> d, e; Bitmap a, b; ImageInfo info;
            CHECK(was.readPage(i, d, err) && z.readPage(i, e, err) && e.size() <= d.size());
            bool ok = decodeImage(d, {Target::MaxWidth, 16000, 0}, a, info, err);
            CHECK(decodeImage(e, {Target::MaxWidth, 16000, 0}, b, info, err) == ok && a.rgb == b.rgb);
        }
        CHECK(shrinkCbz(again.newPath, none, 1u << 30, pr).note == "Already small");
        {   // a gray page stored as colour loses its empty planes, not its pixels
            Bitmap gray; gray.w = 333; gray.h = 250; gray.rgb.resize(333 * 250 * 3);
            for (size_t i = 0; i < gray.rgb.size(); i++) gray.rgb[i] = (uint8_t)((i / 3) * 7 % 251);
            std::vector<uint8_t> one, two;
            CHECK(encodeJpeg(gray, 80, false, one) && repackJpeg(one, two) && two.size() <= one.size());
            std::vector<uint8_t> cut(one.begin(), one.begin() + one.size() / 2);
            CHECK(!repackJpeg(cut, two) && !repackJpeg({1, 2, 3}, two));
        }
        CHECK(!shrinkCbz(book, opt, 1u << 30, pr).note.empty());  // the copy exists already

        opt.replace = true;
        CHECK(shrinkCbz(book, opt, 1000, pr).note == "Not enough free space" && fileSize(book) == size);
        pr.cancel = true;
        CHECK(shrinkCbz(book, opt, 1u << 30, pr).note == "Stopped" && fileSize(book) == size);
        CHECK(!exists(book + ".mds-part"));
        pr.cancel = false;
        r = shrinkCbz(book, opt, 1u << 30, pr);
        CHECK(r.newPath == book && fileSize(book) == r.after && r.after < size && !exists(book + ".mds-old"));

        // Power loss at each stage must never lose the book.
        rename(book.c_str(), (book + ".mds-old").c_str());
        CHECK(recoverShrink(book + ".mds-old") && exists(book));
        fclose(fopen((book + ".mds-part").c_str(), "w"));
        CHECK(recoverShrink(book + ".mds-part") && exists(book) && !exists(book + ".mds-part"));
        CHECK(!recoverShrink(book));
        CHECK(shrinkCbz(dir + "/notzip.cbz", opt, 1u << 30, pr).newPath.empty() && exists(dir + "/notzip.cbz"));
    }
    puts(failed ? "TESTS FAILED" : "ALL TESTS PASSED");
    return failed != 0;
}
