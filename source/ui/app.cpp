#include "app.h"
#include "../core/limits.h"
#include <algorithm>
#include <cmath>

// One ink on tinted pulp paper, like a weekly manga magazine.
static const Theme kDark = {{18, 32, 42}, {28, 48, 60}, {33, 57, 70}, {238, 243, 238},
                            {143, 165, 172}, {255, 92, 122}, {79, 190, 196}};
static const Theme kLight = {{217, 230, 223}, {244, 248, 243}, {184, 208, 198}, {22, 41, 58},
                             {78, 104, 114}, {217, 38, 78}, {47, 149, 168}};

const Theme& App::theme() const { return settings.light ? kLight : kDark; }

Color App::tint(const std::string& name) {
    static const Color paper[4] = {{242, 141, 160}, {242, 200, 75}, {111, 199, 163}, {111, 180, 221}};
    unsigned h = 0;
    for (char c : name) h = h * 31 + (uint8_t)c;
    return paper[(h ^ h >> 7) & 3];
}

bool App::ease(float& v, float target, float speed) const {
    if (v == target) return false;
    v = settings.animate ? v + (target - v) * speed : target;
    if (fabsf(target - v) < 0.01f * (1 + fabsf(target) * 0.1f)) v = target;
    return true;
}

void App::start() {
    memoryLimits = plat::console().smallMemory ? kSmallMemory : kLargeMemory;
    settings.load();
    progress.load();
    worker.start();
    sound.start();
    push(makeLibrary(*this));
}

void App::stop() {
    suspend();
    worker.stop();
    sound.stop();
    stack_.clear();
    dead_.clear();
}

void App::suspend() {
    for (auto& s : stack_) s->suspend();
    progress.save();
}

void App::push(Screen* s) { stack_.emplace_back(s); }

void App::pop() {
    // The screen may still be running its own update, so it is deleted on the next frame.
    dead_.push_back(std::move(stack_.back()));
    stack_.pop_back();
}

void App::toast(const std::string& text, Tone tone) {
    const bool problem = tone == kProblem;
    toast_ = text;
    toastBad_ = problem;
    if (tone != kQuiet) sound.play(problem ? Sfx::Error : Sfx::Done);
    toastUntil_ = plat::nowMs() + (problem ? 4000 : 2200);
}

int App::update(const Input& in) {
    dead_.clear();
    size_t depth = stack_.size();
    Screen* before = stack_.back().get();
    int dirty = worker.poll() ? kBoth : kNothing;
    bool hadToast = !toast_.empty();
    if (hadToast && plat::nowMs() > toastUntil_) {
        toast_.clear();
        dirty |= kBottom;
    }
    dirty |= before->update(in);
    for (size_t i = base(); i + 1 < stack_.size(); i++) dirty |= stack_[i]->idle();
    sound.update(stack_[base()]->music(), settings.music, settings.sounds);
    if (!hadToast && !toast_.empty()) dirty |= kBottom;
    if (stack_.size() != depth || stack_.back().get() != before) dirty = kBoth;
    return dirty;
}

size_t App::base() const {
    size_t i = stack_.size() - 1;
    while (i && stack_[i]->overlay()) i--;
    return i;
}

bool App::wide() const { return stack_[base()]->wide(); }

void App::draw(uint8_t* topFb, uint8_t* bottomFb, int dirty) {
    for (size_t i = base(); i < stack_.size(); i++) {
        Canvas top = dirty & kTop ? Canvas(topFb, 400) : Canvas::off(topFb);
        Canvas bottom = dirty & kBottom ? Canvas(bottomFb, 320) : Canvas::off(bottomFb);
        stack_[i]->draw(top, bottom);
    }
}

// ---- Small helpers
std::string sizeText(uint64_t bytes) {
    if (bytes < 1024 * 1024) return std::to_string((unsigned)((bytes + 1023) / 1024)) + " KB";
    unsigned tenths = (unsigned)(bytes * 10 / (1024 * 1024));
    if (tenths >= 1000) return std::to_string(tenths / 10) + " MB";
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " MB";
}

std::string countText(int n, const char* one) {
    return std::to_string(n) + " " + one + (n == 1 ? "" : "s");
}

void drawDots(Canvas& c, int x, int y, int count, int done, int total, Color on, Color off) {
    int eighths = total > 0 ? (int)((int64_t)done * count * 8 / total) : 0;
    for (int i = 0; i < count; i++, x += 10) {
        c.dot(x, y, 4, off);
        int part = eighths - i * 8;
        if (part > 0) c.dot(x, y, part > 8 ? 8 : part, on);
    }
}

// ---- Sheet
static const int kRowH = 30, kMaxRows = 5;

Sheet::Sheet(App& app, const std::string& title, const std::string& note, std::vector<Row> rows)
    : Screen(app), title_(title), note_(wrapText(bodyFont, note, 296, 3)), rows_(std::move(rows)) {
    shown_ = std::min((int)rows_.size(), note_.size() > 1 ? kMaxRows - 1 : kMaxRows);
}

int Sheet::topEdge() const {
    int h = 36 + (int)note_.size() * 18 + (note_.empty() ? 0 : 4) + shown_ * kRowH + 6;
    return 240 - (int)(h * slide_);
}

int Sheet::rowAt(int x, int y) const {
    int y0 = 240 - 6 - shown_ * kRowH;
    if (x < 8 || x >= 312 || y < y0 || y >= 234) return -1;
    int i = first_ + (y - y0) / kRowH;
    return i < (int)rows_.size() ? i : -1;
}

void Sheet::setLevel(int i, int level) {
    *rows_[i].level = std::min(std::max(level, 0), 5);
    app.settings.save();
    app.sound.setSounds(app.settings.sounds);
    app.sound.play(Sfx::Toggle);
}

int Sheet::choose(int i) {
    Row row = rows_[i];
    if (row.level) {  // goes round: louder, then off
        setLevel(i, *row.level == 5 ? 0 : *row.level + 1);
        return kBoth;
    }
    app.sound.play(row.value ? Sfx::Toggle : Sfx::Open);
    if (!row.value) app.pop();
    if (row.run) row.run();
    return kBoth;
}

int Sheet::update(const Input& in) {
    int dirty = app.ease(slide_, 1, 0.4f) ? kBottom : kNothing;
    int n = (int)rows_.size(), old = sel_;
    if (in.down & kB) {
        app.sound.play(Sfx::Back);
        app.pop();
        return kBoth;
    }
    if (in.down & kA) return choose(sel_);
    if (rows_[sel_].level && in.repeat & (kLeft | kRight)) {
        setLevel(sel_, *rows_[sel_].level + (in.repeat & kRight ? 1 : -1));
        return kBoth;
    }
    if (in.repeat & kDown) sel_ = (sel_ + 1) % n;
    if (in.repeat & kUp) sel_ = (sel_ + n - 1) % n;
    if (in.touch) {
        int i = rowAt(in.tx, in.ty);
        if (pressed_ == -1 && i < 0) {
            pressed_ = in.ty < topEdge() - 8 ? -3 : -2;  // outside closes, title does nothing
        } else if (i >= 0 && pressed_ != -3) {
            pressed_ = sel_ = i;
        }
    } else if (pressed_ != -1) {
        int i = pressed_;
        pressed_ = -1;
        if (i == -3) {
            app.sound.play(Sfx::Back);
            app.pop();
            return kBoth;
        }
        if (i >= 0) return choose(i);
    }
    if (sel_ < first_) first_ = sel_;
    if (sel_ >= first_ + shown_) first_ = sel_ - shown_ + 1;
    if (sel_ == old) return dirty;
    app.sound.play(Sfx::Move);
    return dirty | kBottom;
}

void Sheet::draw(Canvas&, Canvas& c) {
    const Theme& t = app.theme();
    int y = topEdge();
    c.blend({0, 0, 320, 240}, {8, 14, 20}, (int)(130 * slide_));
    c.sheet(y - 3, 8, t.accent);
    c.sheet(y, 8, t.raised);
    const Font& f = titleFor(title_);
    c.text(f, 12, y + 4, fitText(f, title_, 296), t.text);
    y += 36;
    for (auto& line : note_) {
        c.text(bodyFont, 12, y, line, t.dim);
        y += 18;
    }
    if (!note_.empty()) y += 4;
    for (int i = first_; i < first_ + shown_; i++, y += kRowH) {
        bool on = i == sel_;
        const Row& r = rows_[i];
        if (on) {
            c.fill({11, y + 3, 304, kRowH - 4}, t.misprint);
            c.fill({8, y, 304, kRowH - 4}, t.accent);
        }
        Color ink = on ? Color{255, 255, 255} : t.text;
        std::string v = r.value ? r.value() : r.hint;
        int vw = textWidth(bodyFont, v);
        c.text(bodyFont, 18, y + 4, fitText(bodyFont, r.label, 276 - vw), ink);
        if (vw) c.text(bodyFont, 302 - vw, y + 4, v, on ? ink : t.accent);
        for (int k = 0; r.level && k < 5; k++)  // volume as growing print dots
            c.dot(250 + k * 12, y + 13, k < *r.level ? 4 + k : 2, on ? ink : k < *r.level ? t.accent : t.dim);
    }
    if (shown_ < (int)rows_.size()) {  // position marker for long lists
        int track = shown_ * kRowH - 4, h = track * shown_ / (int)rows_.size();
        int y0 = 234 - shown_ * kRowH;
        c.fill({316, y0 + (track - h) * first_ / ((int)rows_.size() - shown_), 2, h}, t.dim);
    }
}
