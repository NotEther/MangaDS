// Drives the whole interface on the PC against a real folder, checks the files it leaves
// behind and saves pictures of both displays.
// Usage: test_ui ROOT SHOTS_DIR   (ROOT holds manga/, made by make_samples.py)
#include "../source/core/cbz.h"
#include "../source/core/library.h"
#include "../source/core/limits.h"
#include "../source/ui/app.h"
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sys/stat.h>
#include <thread>

static int failed = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

static std::string g_root, g_manga, g_data, g_answer;
static bool g_answerOk = true, g_awake = false;

namespace plat {
const char* const kMangaDir = strdup((std::string(getenv("MDS_ROOT")) + "/manga").c_str());
const char* const kDataDir = strdup((std::string(getenv("MDS_ROOT")) + "/data").c_str());
static std::mutex g_mutex, g_waitMutex;
static std::condition_variable g_cv;
static bool g_signal = false;
static std::thread g_thread;

Console g_console = {"New 3DS XL", true, true, false};
const Console& console() { return g_console; }
double nowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
uint64_t freeBytes() { return 1ull << 30; }
void keepAwake(bool on) { g_awake = on; }
int played[8], g_chunks = 0, g_queued = 0;
float g_music = 0;
static int16_t g_buffer[4096];
bool audioStart(int) { return true; }
void audioStop() {}
int16_t* musicBuffer(int) { return g_queued < 8 ? g_buffer : nullptr; }
void musicSubmit() { g_queued++; g_chunks++; }
void musicVolume(float v) { g_music = v; }
void soundLoad(int, const int16_t*, int) {}
void soundPlay(int id, float volume) { played[id] += volume > 0; }
bool askText(const char*, const std::string&, std::string& out, bool) {
    out = g_answer;
    return g_answerOk;
}
void lock() { g_mutex.lock(); }
void unlock() { g_mutex.unlock(); }
void wake() {
    std::lock_guard<std::mutex> g(g_waitMutex);
    g_signal = true;
    g_cv.notify_one();
}
void wait() {
    std::unique_lock<std::mutex> g(g_waitMutex);
    g_cv.wait(g, [] { return g_signal; });
    g_signal = false;
}
bool startWorker(void (*fn)(void*), void* arg) {
    g_thread = std::thread(fn, arg);
    return true;
}
void joinWorker() { g_thread.join(); }
}  // namespace plat

static std::vector<uint8_t> g_top(800 * 240 * 3), g_bottom(320 * 240 * 3);
static App* g_app;
static std::string g_shots;

static int frame(Input in = Input()) {
    int d = g_app->update(in);
    if (d) g_app->draw(g_top.data(), g_bottom.data(), d);
    if (plat::g_queued > 0) plat::g_queued--;  // the speaker uses up a buffer
    return d;
}

static void settle();
static void stick(float x, float y, int frames) {
    Input in;
    in.sx = x;
    in.sy = y;
    if (x > 0.5f) in.stick |= kRight;
    if (x < -0.5f) in.stick |= kLeft;
    if (y > 0.5f) in.stick |= kUp;
    if (y < -0.5f) in.stick |= kDown;
    in.held = in.stick;
    in.down = in.stick;  // the first frame also looks like a button press
    for (int i = 0; i < frames; i++, in.down = 0) frame(in);
    settle();
}

// Fingerprint of both displays, to tell whether a button changed the picture.
static unsigned look() {
    while (!g_app->toastText().empty()) {  // short messages would change the picture
        frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    g_app->draw(g_top.data(), g_bottom.data(), kBoth);
    unsigned h = 1;
    for (size_t i = 0; i < 400 * 240 * 3; i++) h = h * 31 + g_top[i];
    for (uint8_t v : g_bottom) h = h * 31 + v;
    return h;
}

// Runs until nothing has changed for a while; covers load on another thread.
static void settle() {
    int quiet = 0;
    for (int i = 0; i < 20000 && quiet < 40; i++) {
        quiet = frame() ? 0 : quiet + 1;
        // Loading runs on another thread and is many times slower under Valgrind.
        if (g_app->worker.loading()) quiet = 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(quiet >= 40);  // an idle menu must stop redrawing to save battery
}

static void press(uint32_t key, bool wait = true) {
    Input in;
    in.down = in.held = in.repeat = key;
    frame(in);
    if (wait) settle();
}

static void tap(int x, int y) {
    Input in;
    in.touch = true;
    in.tx = x;
    in.ty = y;
    frame(in);
    frame(in);
    frame();
    settle();
}

// Holds the stylus still until the lens has opened and settled.
static void hold(int x, int y) {
    Input in;
    in.touch = true;
    in.tx = x;
    in.ty = y;
    frame(in);
    std::this_thread::sleep_for(std::chrono::milliseconds(240));
    for (int i = 0, quiet = 0; i < 20000 && quiet < 12; i++) {
        quiet = frame(in) || g_app->worker.loading() ? 0 : quiet + 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
static unsigned topLook() {
    unsigned h = 1;
    for (size_t i = 0; i < 400 * 240 * 3; i++) h = h * 31 + g_top[i];
    return h;
}

static void shot(const char* name) {
    g_app->draw(g_top.data(), g_bottom.data(), kBoth);
    FILE* f = fopen((g_shots + "/" + name + ".ppm").c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6 400 484 255\n");
    for (int y = 0; y < 484; y++)
        for (int x = 0; x < 400; x++) {
            const uint8_t* p = nullptr;
            if (y < 240) p = &g_top[(x * 240 + 239 - y) * 3];
            else if (y >= 244 && x >= 40 && x < 360) p = &g_bottom[((x - 40) * 240 + 483 - y) * 3];
            fputc(p ? p[2] : 90, f);
            fputc(p ? p[1] : 90, f);
            fputc(p ? p[0] : 110, f);
        }
    fclose(f);
}

static std::string M(const char* p) { return g_manga + "/" + p; }

int main(int argc, char** argv) {
    g_root = argv[1];
    g_shots = argv[2];
    g_manga = plat::kMangaDir;
    g_data = plat::kDataDir;
    mkdir(g_data.c_str(), 0777);
    mkdir((g_data + "/covers").c_str(), 0777);
    if (getenv("MDS_OLD")) plat::g_console = {"3DS XL", false, true, true};

    if (argc > 3) {  // only take pictures of a real library
        App app;
        g_app = &app;
        app.start();
        settle();
        press(kRight);
        settle();
        shot("real_dark");
        app.settings.light = true;
        shot("real_light");
        press(kX);
        shot("real_options");
        app.settings.light = false;
        press(kDown);
        press(kDown);
        press(kDown);
        press(kA);
        shot("real_levels");
        press(kB);
        press(kA);
        for (int i = 0; i < 24; i++) press(kR);
        shot("real_big");
        press(kX);
        stick(-1, 0, 20);
        shot("real_zoom");
        press(kX);
        press(kX);
        press(kY);
        shot("real_book");
        press(kY);
        shot("real_panel1");
        press(kA);
        shot("real_panel2");
        hold(100, 34);
        shot("real_lens1");
        hold(170, 32);
        shot("real_lens2");
        settle();
        press(kStart);
        shot("real_menu");
        press(kB);
        app.stop();
        return 0;
    }

    // Root holds: [Berserk 2 books] [Empty] then loose books a..., ending with broken.cbz
    {
        App app;
        g_app = &app;
        app.start();
        settle();
        shot("01_folder");
        std::vector<Item> items = listFolder(g_manga);
        CHECK(items.size() >= 10 && items[0].folder && items[1].folder && !items[2].folder);
        press(kRight);
        shot("02_empty_folder");
        press(kRight);
        shot("03_book");

        // Read a few pages, leave, and find the place kept.
        uint64_t key = items[2].key;
        CHECK(plat::g_chunks > 0 && plat::g_music > 0);  // menu music
        press(kA);
        CHECK(app.settings.hinted && plat::g_music == 0);  // silent while reading
        shot("04_reader");
        unsigned first1 = look();
        press(kRight);  // already at the first page
        CHECK(look() == first1);
        press(kLeft);
        unsigned page2 = look();
        CHECK(page2 != first1);
        stick(-1, 0, 30);  // the Circle Pad moves the page and never turns it
        unsigned moved = look();
        CHECK(moved != page2);
        stick(1, 0, 10);
        CHECK(look() != moved);
        press(kSelect);  // centres it again
        CHECK(look() == page2);
        stick(-1, 0, 10);
        press(kR);
        press(kRight);
        CHECK(look() == page2);  // a turned page starts centred again
        unsigned topBefore = topLook();
        hold(160, 60);  // the lens shows up while the stylus is held, and leaves no trace
        CHECK(topLook() != topBefore);
        shot("05_lens_big");
        unsigned lens = topLook();
        hold(60, 200);
        CHECK(topLook() != lens);  // follows to another spot
        settle();
        CHECK(look() == page2);
        hold(2, 2);  // beside or on the page edge: nothing may break
        settle();
        CHECK(look() == page2);
        press(kX);  // 1.25
        press(kX);  // 2
        unsigned zoomed = look();
        shot("05b_zoomed");
        stick(1, 0, 60);
        CHECK(look() == zoomed);  // manga starts at the right edge, nothing further right
        stick(-1, -1, 80);
        CHECK(look() != zoomed);
        shot("05c_zoom_moved");
        press(kX);
        CHECK(look() == page2);

        press(kY);  // book view
        CHECK(app.settings.view == 1);
        shot("05d_book");
        press(kDown);  // the reader's left, so the next pair
        shot("05e_book_next");
        press(kUp);
        unsigned pair = look();
        hold(100, 60);
        CHECK(look() != pair);
        shot("05e2_lens_book");
        settle();
        CHECK(look() == pair);
        press(kSelect);
        shot("05f_book_shifted");
        CHECK(look() != pair);
        press(kSelect);
        press(kX);
        shot("05g_book_zoom");
        stick(1, 1, 40);
        press(kX);
        press(kX);

        press(kY);  // panels
        CHECK(app.settings.view == 2);
        shot("05h_panel");
        unsigned panel = look();
        press(kA);
        CHECK(look() != panel);
        shot("05i_panel2");
        press(kL);
        press(kR);
        press(kRight);  // back over the page edge, to the last panel of the page before
        shot("05j_panel_last");
        unsigned stop = look();
        hold(160, 50);
        shot("05j2_lens_panel");
        settle();
        CHECK(look() == stop);
        stick(0.6f, 0, 10);
        unsigned off = look();
        press(kSelect);
        unsigned middle = look();
        CHECK(middle != off);
        press(kSelect);
        press(kSelect);
        CHECK(look() == middle);
        tap(280, 190);  // the same button on the screen
        tap(280, 190);
        CHECK(look() == middle);
        stick(0.6f, 0.6f, 10);
        press(kX);
        press(kX);
        tap(160, 200);

        press(kStart);  // menu: view, page number
        shot("05k_menu");
        press(kA);
        CHECK(app.settings.view == 3);
        press(kA);
        CHECK(app.settings.view == 0);
        press(kDown);
        g_answer = "999";
        press(kA);
        shot("05l_last_page");
        press(kStart);
        press(kDown);
        g_answer = "2";
        press(kA);
        CHECK(look() == page2);

        app.settings.wide = true;
        settle();
        CHECK(app.wide());
        press(kStart);
        CHECK(app.wide());  // the menu must not change the display mode underneath
        press(kB);
        for (int v = 0; v < 4; v++) press(kY);
        app.settings.wide = false;
        settle();
        for (int i = 0; i < 12; i++) press(i % 3 ? kLeft : kRight, false);  // hurried turning
        settle();
        press(kStart);
        press(kDown);
        g_answer = "2";
        press(kA);
        CHECK(look() == page2);
        press(kB);
        CHECK(app.progress.find(key) && app.progress.find(key)->page == 1);
        CHECK(plat::played[(int)Sfx::Page] > 10 && plat::played[(int)Sfx::Back] > 0);
        shot("06_progress");

        // Mark two books and move them into a new folder with a Russian name.
        press(kY);
        press(kRight);
        press(kY);
        shot("07_marked");
        std::string first = baseName(items[2].path), second = baseName(items[3].path);
        press(kX);
        shot("08_options");
        press(kA);  // Move to folder
        shot("09_pick_folder");
        g_answer = "Моя полка";
        press(kA);  // + New folder
        shot("10_moved");
        CHECK(exists(M("Моя полка/") + first) && exists(M("Моя полка/") + second));
        CHECK(!exists(M(first.c_str())));
        press(kA);  // the new folder is selected, go in
        shot("11_inside");
        CHECK(app.progress.find(bookKey(first, fileSize(M("Моя полка/") + first))));

        // Rename keeps progress; a taken or impossible name is refused.
        g_answer = "Renamed: book?";
        press(kX);
        press(kDown);
        press(kA);
        CHECK(exists(M("Моя полка/Renamed book.cbz")));
        uint64_t renamed = bookKey("Renamed book.cbz", fileSize(M("Моя полка/Renamed book.cbz")));
        CHECK(app.progress.find(renamed) && app.progress.find(renamed)->page == 1);
        g_answer = second.substr(0, second.size() - 4);
        press(kX);
        press(kDown);
        press(kA);
        CHECK(exists(M("Моя полка/Renamed book.cbz")) && exists(M("Моя полка/") + second));
        shot("12_name_taken");
        g_answerOk = false;
        press(kSelect);
        g_answerOk = true;

        // Back, by touch: first tap selects, second opens; footer opens settings.
        press(kB);
        tap(8 + 2, 60);
        tap(8 + 62 + 10, 60);
        shot("13_touch_selected");
        tap(270, 225);
        shot("14_settings_dark");
        press(kA);  // theme
        shot("15_settings_light");
        CHECK(app.settings.light);
        press(kDown);
        press(kDown);
        press(kDown);
        for (int i = 0; i < 4; i++) press(kLeft);
        CHECK(app.settings.music == 0);
        int chunks = plat::g_chunks;
        settle();
        CHECK(plat::g_chunks == chunks);  // switched off means no work at all
        press(kDown);
        press(kRight);
        press(kRight);
        press(kRight);
        CHECK(app.settings.sounds == 5);
        press(kA);
        CHECK(app.settings.sounds == 0);
        shot("15b_volume");
        int before = plat::played[(int)Sfx::Move];
        press(kUp);
        CHECK(plat::played[(int)Sfx::Move] == before);
        press(kB);
        press(kRight);
        press(kRight);
        shot("16_light_library");
        app.stop();
        CHECK(!app.quit);
    }
    {
        // Settings and progress survive a restart; no animations this time.
        App app;
        g_app = &app;
        app.start();
        CHECK(app.settings.light && app.settings.music == 0 && app.settings.sounds == 0);
        app.settings.light = false;
        app.settings.animate = false;
        settle();

        // Shrink a whole folder and keep the originals.
        std::vector<Item> items = listFolder(g_manga);
        CHECK(items[0].folder && items[0].books == 2);
        press(kX);
        press(kDown);
        press(kDown);
        press(kA, true);  // Make smaller
        shot("17_shrink_size");
        press(kUp);       // Custom, the last row
        press(kA);
        press(kDown);
        press(kA);
        shot("17b_custom");
        press(kB);
        press(kX);
        press(kDown);
        press(kDown);
        press(kA);
        press(kDown);
        press(kDown);     // Good
        press(kA);
        shot("18_shrink_keep");
        press(kA, false);
        for (int i = 0; i < 4000 && app.worker.shrinking(); i++) {
            frame();
            if (app.worker.progress.page == 2) shot("19_shrinking");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(!app.worker.shrinking());
        settle();
        shot("20_shrunk");
        CHECK(!g_awake);
        press(kA);
        std::vector<Item> in = listFolder(items[0].path);
        CHECK(in.size() == 4);
        for (auto& b : in) {
            Cbz z;
            std::string err;
            CHECK(z.open(b.path, err) && z.pageCount() == 4);
            bool small = b.name.find("(640px 78)") != std::string::npos;
            CHECK((shrunkWidth(z.comment()) == 640) == small);
        }

        // Scroll to the end: a broken file shows up as unreadable and doesn't crash.
        for (int i = 0; i < 12; i++) press(kR);
        shot("21_broken");
        press(kA);
        shot("22_broken_open");
        press(kB);
        press(kStart);
        press(kUp);
        press(kA);
        CHECK(app.quit);
        app.stop();
    }
    {
        // An older console: detected by itself, but the mode can still be chosen.
        plat::g_console = {"2DS", false, false, true};
        App app;
        g_app = &app;
        app.start();
        app.settings.animate = app.settings.wide = true;
        app.settings.view = app.settings.zoom = 0;
        CHECK(app.settings.mode == 0 && app.performance() && !app.wideTop());
        CHECK(memoryLimits.decode == kSmallMemory.decode);
        settle();
        press(kStart);
        for (int i = 0; i < 5; i++) press(kDown);
        shot("23_old_settings");
        press(kA);
        CHECK(app.settings.mode == 1 && !app.performance() && !app.wideTop());  // a 2DS is never wide
        press(kA);
        CHECK(app.settings.mode == 2 && app.performance());
        press(kDown);
        press(kA);
        CHECK(app.settings.wide);  // can't be changed here
        shot("24_old_wide");
        press(kB);
        std::vector<Item> items = listFolder(g_manga);
        for (size_t i = 0; items[i].folder; i++) press(kRight);  // the first loose book
        press(kA);
        settle();
        CHECK(!app.wide());
        press(kLeft, false);  // no sliding page: the turn is finished at once
        settle();
        CHECK(frame() == kNothing);
        unsigned big = look();
        press(kY);
        press(kY);  // panels
        shot("25_old_panel");
        hold(160, 60);
        shot("26_old_lens");
        settle();
        unsigned stop = look();  // also waits until the view's name is gone
        press(kA, false);
        CHECK(frame() == kNothing && look() != stop);  // the camera jumps instead of gliding
        plat::g_console = {"New 3DS XL", true, true, false};
        press(kY);
        press(kY);
        CHECK(app.settings.view == 0 && look() == big);
        app.settings.mode = 0;  // changes while a book is open
        settle();
        CHECK(!app.performance() && app.wide());
        press(kB);

        // Scroll view on a long-strip book: it opens there by itself, without changing the setting.
        const std::string strip = g_root + "/strip.cbz";
        for (int mode : {0, 2}) {
            app.settings.mode = mode;
            app.progress.set(77, 0, 6);
            app.push(makeReader(app, strip, 77));
            settle();
            CHECK(app.settings.view == 0);
            shot(mode ? "33_old_scroll" : "30_scroll");
            unsigned first = look();
            stick(0, 1, 30);  // nothing above the first page
            CHECK(look() == first);
            stick(0, -1, 150);  // down across the join of pages 1 and 2
            shot(mode ? "34_old_scroll_join" : "31_scroll_join");
            CHECK(look() != first);
            press(kB);
            CHECK(app.progress.find(77) && app.progress.find(77)->page == 1);
            app.push(makeReader(app, strip, 77));  // back where it was left
            settle();
            unsigned again = look();
            press(kL);  // to page 1; there is nothing before it
            press(kL);
            CHECK(look() == first);
            for (int i = 0; i < 8; i++) press(kR);  // the last page: stops at the bottom
            stick(0, -1, 200);
            unsigned end = look();
            stick(0, -1, 30);
            CHECK(look() == end && look() != again);
            shot(mode ? "35_old_scroll_end" : "32_scroll_end");
            Input in;  // a quick flick keeps sliding after the stylus is lifted
            in.touch = true;
            in.tx = 160;
            for (in.ty = 40; in.ty <= 200; in.ty += 40) frame(in);
            frame();
            unsigned lifted = look();
            for (int i = 0; i < 5; i++) frame();
            CHECK(look() != lifted);
            settle();
            unsigned plain = topLook();
            hold(160, 100);  // the lens works here too
            CHECK(topLook() != plain);
            settle();
            for (int i = 0; i < 12; i++) press(i % 2 ? kL : kR, false);  // hurried
            settle();
            press(kB);
        }
        CHECK(app.settings.view == 0);
        app.stop();
    }
    puts(failed ? "UI TESTS FAILED" : "UI TESTS PASSED");
    return failed != 0;
}
