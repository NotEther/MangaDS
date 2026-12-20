#pragma once
// The app is a stack of screens. Each one lives in its own file and only knows about App.
#include "../platform.h"
#include "../sound.h"
#include "../store.h"
#include "../worker.h"
#include "canvas.h"
#include <functional>
#include <memory>

// Same bit values as libctru, so the console's buttons pass straight through.
enum Key : uint32_t {
    kA = 1 << 0, kB = 1 << 1, kSelect = 1 << 2, kStart = 1 << 3,
    kRight = 1 << 4, kLeft = 1 << 5, kUp = 1 << 6, kDown = 1 << 7,
    kR = 1 << 8, kL = 1 << 9, kX = 1 << 10, kY = 1 << 11,
};

struct Input {
    uint32_t down = 0, held = 0, repeat = 0;  // D-pad and Circle Pad share the direction keys
    uint32_t stick = 0;                       // direction keys that came from the Circle Pad
    float sx = 0, sy = 0;                     // Circle Pad, -1 to 1, right and up
    bool touch = false;
    int tx = 0, ty = 0;
};

enum Dirty { kNothing = 0, kTop = 1, kBottom = 2, kBoth = 3 };

struct Theme {
    Color bg, raised, tone, text, dim, accent, misprint;
};

class App;

class Screen {
public:
    explicit Screen(App& app) : app(app) {}
    virtual ~Screen() {}
    virtual int update(const Input& in) = 0;  // returns which displays need redrawing
    virtual void draw(Canvas& top, Canvas& bottom) = 0;
    virtual int idle() { return 0; }            // like update, while a pop-up is on top
    virtual bool overlay() const { return false; }  // drawn over the screen below it
    virtual bool wide() const { return false; }     // wants the 800px top display
    virtual bool music() const { return false; }    // plays the menu music
    virtual void suspend() {}                       // save now, the app may be closed

protected:
    App& app;
};

class App {
public:
    void start();
    void stop();
    int update(const Input& in);
    void draw(uint8_t* top, uint8_t* bottom, int dirty);
    bool wide() const;
    void suspend();

    void push(Screen* s);
    void pop();
    enum Tone { kGood, kProblem, kQuiet };
    void toast(const std::string& text, Tone tone = kGood);
    const std::string& toastText() const { return toast_; }
    bool toastIsProblem() const { return toastBad_; }

    const Theme& theme() const;
    static Color tint(const std::string& name);  // paper colour of a folder
    // Moves v towards target; returns true while it is still moving.
    bool ease(float& v, float target, float speed = 0.3f) const;
    // Performance mode, for older consoles: less work while reading.
    bool performance() const { return settings.mode == 2 || (settings.mode == 0 && !plat::console().isNew); }
    bool wideTop() const { return settings.wide && !performance() && plat::console().wide; }

    Settings settings;
    Progress progress;
    Worker worker;
    Sound sound;
    bool quit = false;

private:
    size_t base() const;  // the screen under any pop-ups
    std::vector<std::unique_ptr<Screen>> stack_, dead_;
    std::string toast_;
    double toastUntil_ = 0;
    bool toastBad_ = false;
};

// Pop-up list on the bottom screen, used for every menu.
class Sheet : public Screen {
public:
    struct Row {
        std::string label;
        std::function<void()> run;
        std::function<std::string()> value = nullptr;  // shown on the right; the sheet then stays open
        int* level = nullptr;                          // or a volume from 0 to 5
        std::string hint = "";                         // or plain text on the right
    };
    Sheet(App& app, const std::string& title, const std::string& note, std::vector<Row> rows);
    int update(const Input& in) override;
    void draw(Canvas& top, Canvas& bottom) override;
    bool overlay() const override { return true; }

private:
    int topEdge() const;
    int rowAt(int x, int y) const;
    int choose(int row);
    void setLevel(int row, int level);

    std::string title_;
    std::vector<std::string> note_;
    std::vector<Row> rows_;
    int sel_ = 0, first_ = 0, shown_, pressed_ = -1;
    float slide_ = 0;
};

Screen* makeLibrary(App& app);
Screen* makeReader(App& app, const std::string& path, uint64_t key);
Screen* makeShrink(App& app, const std::vector<std::string>& books, const ShrinkOptions& opt,
                   std::function<void()> done);
Screen* makeSettings(App& app);

std::string sizeText(uint64_t bytes);
std::string countText(int n, const char* one);  // "1 book", "3 books"
void drawDots(Canvas& c, int x, int y, int count, int done, int total, Color on, Color off);
