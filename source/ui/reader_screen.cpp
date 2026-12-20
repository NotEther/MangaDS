// Reading: big page across both screens, book view, panel by panel, and one long strip.
#include "../core/library.h"
#include "../core/spreads.h"
#include "../core/view.h"
#include "../pages.h"
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
enum View { kBig, kBook, kPanels, kScroll, kViews };
const char* const kViewNames[kViews] = {"Big page", "Book", "Panels", "Scroll"};
const float kZooms[kViews][3] = {{1, 1.25f, 2}, {1, 1.5f, 2.25f}, {1, 1.5f, 1.5f}, {1, 1, 1}};
const int kZoomCount[kViews] = {3, 3, 2, 1};
const Color kWhite = {240, 244, 240}, kGray = {143, 165, 172}, kBlack = {0, 0, 0}, kInk = {10, 18, 24};

// Everything that decides what is on the screens.
struct Shot {
    int view = kBig, page = 0, zoom = 0;
    float u = 0, v = 0;  // how far the page has been moved, in pixels; scroll: v is how far down this page
    int stop = 0;        // panel view; -1 is the last one
};

class Reader : public Screen {
public:
    Reader(App& app, const std::string& path, uint64_t key);
    ~Reader() override {
        if (pages_) app.worker.detach();
    }
    bool wide() const override { return app.wideTop() && pages_; }
    void suspend() override;
    int update(const Input& in) override;
    int idle() override;
    void draw(Canvas& top, Canvas& bottom) override;

private:
    struct Layout {
        std::vector<Place> places;
        int du = 0, dv = 0;  // size of everything together
        bool any = false, exact = false;
        std::string err;
        const PageImage* main = nullptr;
    };

    float zoomOf(const Shot& s) const { return kZooms[s.view][s.zoom]; }
    const Spread& spreadOf(const Shot& s) const { return spreads_[spreadWith(spreads_, s.page)]; }
    std::vector<PageKey> keys(const Shot& s) const;
    PageKey stripKey(int page) const;
    int stripHeight(int page) const;
    void stripMoved(const Shot& was);
    Layout layout(const Shot& s) const;
    const std::vector<Stop>& stops(const Shot& s);
    bool next(const Shot& from, int dir, Shot& to) const;
    void request();
    void go(Shot to, int dir);
    void arrive();
    void corner(Shot& s) const;
    void clampMove(Shot& s) const;
    int lastVisible() const;
    void setView(int view);
    void cycleZoom();
    void shiftPairs();
    void goToPage();
    void menu();
    void leave();
    int turn(int dir, bool wholePage);
    int move(const Input& in);
    bool tapPanel(int x, int y);
    int animate();
    void aimCamera(bool jump);
    void centre();
    PageKey lensKey(int page) const;
    bool spot(int tx, int ty, int& page, Place& at) const;
    void aimLens(bool jump);
    int holdLens(const Input& in);
    Rect centreButton(int right) const { return {right + 6, 172, 314 - right, 44}; }
    void addPlaces(std::vector<Place>& out, const Shot& s, float u, float v) const;
    void drawProblem(Canvas& c, const std::string& err);
    void drawPanels(Canvas& top, Canvas& bottom);
    void pill(Canvas& c, const std::string& text);

    std::string err_;
    uint64_t key_;
    Pages* pages_ = nullptr;  // owned by the worker
    Shot now_, old_;          // old_ stays on screen until now_ is ready
    bool waiting_ = false, slow_ = false, info_ = false, seenLtr_ = false, seenWide_ = false, seenFast_ = false;
    double since_ = 0;
    int dir_ = 0, turns_ = 0;
    float slide_ = 0;
    std::vector<Spread> spreads_;
    std::set<int> shifted_;
    std::vector<Stop> stops_;
    int stopsPage_ = -1;
    float camX_ = 0, camY_ = 0, camScale_ = 1, toX_ = 0, toY_ = 0, toScale_ = 1;
    // Lens: the page under the stylus, enlarged on the top screen.
    int lensPage_ = -1, lensX_ = 0, lensY_ = 0;
    bool lens_ = false, lensReady_ = false;
    Place lensAt_ = {};
    Box lensBox_ = {};  // empty when no bubble was found
    float eyeX_ = 0, eyeY_ = 0, eyeScale_ = 1, eyeToX_ = 0, eyeToY_ = 0, eyeToScale_ = 1;
    double touchedAt_ = 0;
    // Scroll view: a stylus flick keeps sliding; the page number shows for a moment.
    float fling_ = 0, speed_ = 0;
    double numberAt_ = 0;
    bool number_ = false, checkedTall_ = false;
    bool touching_ = false, dragged_ = false;
    int startX_ = 0, startY_ = 0, lastX_ = 0, lastY_ = 0;
};

Reader::Reader(App& app, const std::string& path, uint64_t key) : Screen(app), key_(key) {
    pages_ = Pages::open(path, key, err_);
    if (!pages_) return;
    app.worker.attach(pages_);
    if (const Progress::Mark* m = app.progress.find(key)) {
        if (m->page > 0 && m->page + 1 < pages_->count()) now_.page = m->page;
        shifted_ = m->shifted;
    }
    now_.view = app.settings.view;
    now_.zoom = now_.view == kBig ? app.settings.zoom : 0;
    seenLtr_ = app.settings.leftToRight;
    seenWide_ = app.wideTop();
    seenFast_ = app.performance();
    go(now_, 0);
    if (app.settings.hinted < 2) {  // one tip each time a book is opened
        app.toast(app.settings.hinted++ ? "Hold the stylus on a bubble to enlarge it"
                                        : "Y  view     X  zoom     START  menu", App::kQuiet);
        app.settings.save();
    }
}

void Reader::suspend() {
    if (!pages_) return;
    app.progress.set(key_, lastVisible(), pages_->count());
    app.progress.setShifted(key_, shifted_);
}

void Reader::leave() {
    suspend();
    app.progress.save();
    app.sound.play(Sfx::Back);
    app.pop();
}

// ---- What to load
std::vector<PageKey> Reader::keys(const Shot& s) const {
    const int z = (int)(zoomOf(s) * 80 + 0.5f);  // zoom in 1/80, so sizes are whole pixels
    const int dense = app.wideTop() ? 2 : 1;
    if (s.view == kBig) return {{s.page, {Target::Width, 4 * z, 0, Order::Upright, dense}, 0}};
    if (s.view == kScroll) {  // the pages on the screens, from the top
        std::vector<PageKey> out;
        float top = -s.v;
        for (int i = s.page; i < pages_->count() && top < kCanvasH; i++) {
            out.push_back(stripKey(i));
            top += stripHeight(i);
        }
        return out;
    }
    if (s.view == kPanels)
        return {{s.page, {Target::Width, app.performance() ? 640 : 800, 0, Order::Upright, 1}, app.settings.leftToRight ? 'l' : 'r'}};
    std::vector<PageKey> out;
    if (spreads_.empty()) return out;
    const Spread& p = spreadOf(s);
    Target t = {Target::Fit, (p.whole ? 6 : 3) * z, 4 * z, Order::Sideways, dense};
    if (p.first >= 0) out.push_back({p.first, t, 0});
    if (p.second >= 0) out.push_back({p.second, t, 0});
    return out;
}

// Scroll view: every page as wide as the bottom screen, so they line up.
PageKey Reader::stripKey(int page) const {
    return {page, {Target::Width, kBottomW, 0, Order::Upright, app.wideTop() ? 2 : 1}, 0};
}

// Pages not loaded yet are guessed to be as tall as the current one.
int Reader::stripHeight(int page) const {
    const PageKey k = stripKey(page);
    const PageImage* p = pages_->get(k);
    if (!p) p = pages_->similar(k);
    if (!p && page != now_.page) {
        p = pages_->get(stripKey(now_.page));
        if (!p) p = pages_->similar(stripKey(now_.page));
    }
    if (!p) return kCanvasH;
    if (!p->err.empty()) return kScreenH;  // room for the message
    int w, h;
    targetSize(k.target, p->info.srcW, p->info.srcH, w, h);
    return std::max(h, 8);
}

Reader::Layout Reader::layout(const Shot& s) const {
    Layout l;
    std::vector<PageKey> all = keys(s);
    if (all.empty()) return l;
    if (s.view == kScroll) {  // one below the other; missing pages stay black until they arrive
        l.exact = true;
        int above = 0;
        for (auto& k : all) {
            const PageImage* p = pages_->get(k);
            if (!p) {
                l.exact = false;
                p = pages_->similar(k);
            }
            const int h = stripHeight(k.page);
            if (k.page == s.page) {
                l.any = p != nullptr;
                l.main = p;
            }
            if (p && !p->err.empty() && l.err.empty())
                l.err = "Can't show page " + std::to_string(k.page + 1) + "\n" + p->err;
            if (p && p->err.empty()) l.places.push_back({&p->image, -kBottomW / 2, kCanvasH / 2 - above - h, kBottomW, h});
            above += h;
        }
        l.du = kBottomW;
        l.dv = above;
        return l;
    }
    l.any = l.exact = true;
    for (auto& k : all) {
        const PageImage* p = pages_->get(k);
        if (!p) {
            l.exact = false;
            p = pages_->similar(k);
        }
        if (!p) return Layout();
        if (!l.main) l.main = p;
        if (!p->err.empty()) {
            if (l.err.empty()) l.err = "Can't show page " + std::to_string(k.page + 1) + "\n" + p->err;
            continue;
        }
        int w, h;
        targetSize(k.target, p->info.srcW, p->info.srcH, w, h);
        Place q = {&p->image, -w / 2, -h / 2, w, h};
        if (s.view == kBook) {  // u runs down the page, v across it; pages meet at the hinge
            const Spread& spread = spreadOf(s);
            bool right = (k.page == spread.first) != app.settings.leftToRight;
            q = {&p->image, -h / 2, spread.whole ? -w / 2 : right ? 0 : -w, h, w};
            l.dv = spread.whole ? w : std::max(l.dv, w * 2);
        } else {
            l.dv = h;
        }
        l.du = std::max(l.du, q.du);
        l.places.push_back(q);
    }
    return l;
}

const std::vector<Stop>& Reader::stops(const Shot& s) {
    if (stopsPage_ == s.page) return stops_;
    stops_.clear();
    const PageImage* p = pages_->get(keys(s)[0]);
    if (p && p->err.empty()) {
        stops_ = makeStops(p->panels, p->image.w, p->image.h, app.settings.leftToRight);
        stopsPage_ = s.page;
    }
    return stops_;
}

// Finds the page before or after. False at either end of the book.
bool Reader::next(const Shot& from, int dir, Shot& to) const {
    to = from;
    to.stop = 0;
    if (from.view == kBook) {
        if (spreads_.empty()) return false;
        int i = spreadWith(spreads_, from.page) + dir;
        if (i < 0 || i >= (int)spreads_.size()) return false;
        to.page = spreads_[i].page();
        return true;
    }
    to.page = from.page + dir;
    return to.page >= 0 && to.page < pages_->count();
}

// This page first, then the next one, then the one before.
void Reader::request() {
    std::vector<PageKey> all = keys(now_), keep;
    if (lensPage_ >= 0) all.push_back(lensKey(lensPage_));
    Shot s;
    if (now_.view == kBook && spreads_.empty()) pages_->measure();
    if (now_.view == kScroll) {  // two pages ahead and one behind
        const int last = all.empty() ? now_.page : all.back().page;
        for (int i : {last + 1, last + 2, now_.page - 1})
            if (i >= 0 && i < pages_->count()) all.push_back(stripKey(i));
    } else {
        for (int dir : {1, -1})
            if (next(now_, dir, s))
                for (auto& k : keys(s)) all.push_back(k);
    }
    if (waiting_ || !layout(now_).exact) {  // keep something to show meanwhile
        keep = keys(old_);
        Shot other = now_;
        for (other.zoom = 0; other.zoom < kZoomCount[now_.view]; other.zoom++)
            for (auto& k : keys(other)) keep.push_back(k);
    }
    pages_->want(all, keep);
}

// ---- Moving around
// Starts at the top, on the side where reading starts. clampMove then brings it onto the page.
void Reader::corner(Shot& s) const {
    const float far = 100000, side = app.settings.leftToRight ? far : -far;
    s.u = s.v = 0;
    if (s.view == kScroll) return;
    if (s.view == kBig) {
        if (zoomOf(s) > 1.5f) s.u = side;
        s.v = -far;
    } else if (s.view == kBook) {
        s.u = far;
        if (zoomOf(s) > 1) s.v = side;
    }
}

void Reader::clampMove(Shot& s) const {
    if (s.view == kPanels) return;
    if (s.view == kScroll) {  // hands over to the next or previous page, and stops at both ends
        const int n = pages_->count();
        auto settle = [&] {
            for (int guard = 0; guard <= n; guard++) {
                if (s.v < 0 && s.page > 0) {
                    s.v += stripHeight(--s.page);
                } else if (s.v >= stripHeight(s.page) && s.page + 1 < n) {
                    s.v -= stripHeight(s.page++);
                } else {
                    break;
                }
            }
            s.v = std::max(s.v, 0.f);
        };
        settle();
        float below = -s.v;
        for (int i = s.page; i < n && below < kCanvasH; i++) below += stripHeight(i);
        if (below < kCanvasH) {
            s.v -= kCanvasH - below;
            settle();
        }
        s.u = std::min(std::max(s.u, -40.f), 40.f);
        return;
    }
    Layout l = layout(s);
    if (!l.any) return;
    // The bottom screen is the narrower one, so both edges must be able to reach it.
    float mu = std::max(0, l.du - kBottomW) / 2.f, mv = std::max(0, l.dv - kCanvasH) / 2.f;
    if (s.view == kBig) mu = std::max(mu, 40.f);  // a little play even when everything fits
    s.u = std::min(std::max(s.u, -mu), mu);
    s.v = std::min(std::max(s.v, -mv), mv);
}

void Reader::go(Shot to, int dir) {
    if (!waiting_) old_ = now_;
    now_ = to;
    dir_ = dir;
    slide_ = 0;
    waiting_ = true;
    slow_ = false;
    lens_ = false;
    lensPage_ = -1;
    since_ = plat::nowMs();
    corner(now_);
    arrive();
    request();
}

// Switches to the new page once it can be drawn.
void Reader::arrive() {
    if (!waiting_) return;
    Layout l = layout(now_);
    if (!l.any || (now_.view == kPanels && !l.exact)) return;
    waiting_ = false;
    clampMove(now_);
    if (now_.view == kPanels) {
        int n = (int)stops(now_).size();
        if (now_.stop < 0 || now_.stop >= n) now_.stop = std::max(0, n - 1);
        aimCamera(true);
    } else if (dir_ && app.settings.animate && !app.performance() && old_.view == now_.view && now_.view != kScroll &&
               zoomOf(now_) < 1.5f &&
               layout(old_).any) {
        slide_ = (float)dir_;
    }
}

int Reader::lastVisible() const {
    if (now_.view != kBook || spreads_.empty()) return now_.page;
    const Spread& s = spreadOf(now_);
    return s.last() + 1 == pages_->count() ? s.last() : s.page();
}

int Reader::turn(int dir, bool wholePage) {
    if (now_.view == kPanels && !wholePage && !waiting_) {
        int k = now_.stop + dir;
        if (k >= 0 && k < (int)stops(now_).size()) {
            now_.stop = k;
            now_.u = now_.v = 0;
            aimCamera(false);
            app.sound.play(Sfx::Move);
            return kBoth;
        }
    }
    Shot to;
    if (now_.view == kScroll && dir < 0 && now_.v > 24) {
        to = now_;
    } else if (!next(now_, dir, to)) {
        return kNothing;
    }
    fling_ = 0;
    if (now_.view == kPanels && !wholePage && dir < 0) to.stop = -1;
    go(to, dir);
    app.sound.play(Sfx::Page);
    suspend();
    if (++turns_ % 5 == 0) app.progress.save();
    return waiting_ ? kNothing : kBoth;
}

void Reader::setView(int view) {
    Shot to = now_;
    to.view = view;
    to.zoom = view == kBig ? app.settings.zoom : 0;
    to.stop = 0;
    app.settings.view = view;
    app.settings.save();
    go(to, 0);
    app.toast(view == kBook ? "Book: turn the 3DS clockwise" : view == kScroll ? "Scroll: slide down to read" : kViewNames[view],
              App::kQuiet);
}

void Reader::cycleZoom() {
    float before = zoomOf(now_);
    old_ = now_;
    Shot start = now_;
    corner(start);
    clampMove(start);
    const bool untouched = start.u == now_.u && start.v == now_.v;
    now_.zoom = (now_.zoom + 1) % kZoomCount[now_.view];
    if (now_.view == kPanels) {
        aimCamera(false);
        return;
    }
    if (now_.view == kBig) {
        app.settings.zoom = now_.zoom;
        app.settings.save();
    }
    slide_ = 0;
    if (untouched || now_.zoom == 0) {
        corner(now_);
    } else {
        now_.u *= zoomOf(now_) / before;
        now_.v *= zoomOf(now_) / before;
    }
    clampMove(now_);
    request();
}

void Reader::shiftPairs() {
    const std::vector<bool>* wide = pages_->widePages();
    if (!wide || (*wide)[now_.page]) return;
    int at = runStart(*wide, now_.page);
    if (!shifted_.erase(at)) shifted_.insert(at);
    spreads_ = makeSpreads(*wide, shifted_);
    now_.page = spreadOf(now_).page();
    go(now_, 0);
    suspend();
}

void Reader::goToPage() {
    std::string text, hint = "Page 1 to " + std::to_string(pages_->count());
    if (!plat::askText(hint.c_str(), "", text, true)) return;
    Shot to = now_;
    to.page = std::min(std::max(atoi(text.c_str()) - 1, 0), pages_->count() - 1);
    to.stop = 0;
    go(to, 0);
    suspend();
}

void Reader::menu() {
    std::vector<Sheet::Row> rows;
    rows.push_back({"View", [this] { setView((now_.view + 1) % kViews); }, [this] { return std::string(kViewNames[now_.view]); }});
    rows.push_back({"Go to page", [this] { goToPage(); }, nullptr});
    if (now_.view == kBook) rows.push_back({"Move page pairs by one", [this] { shiftPairs(); }, nullptr});
    rows.push_back({"Page details", [this] { info_ = !info_; }, [this] { return std::string(info_ ? "On" : "Off"); }});
    rows.push_back({"Settings", [this] { app.push(makeSettings(app)); }, nullptr});
    rows.push_back({"Back to library", [this] { leave(); }, nullptr});
    app.push(new Sheet(app, "Page " + std::to_string(now_.page + 1) + " of " + std::to_string(pages_->count()), "", rows));
}

// Panel view: points the camera at the current stop, plus any manual movement.
void Reader::aimCamera(bool jump) {
    const std::vector<Stop>& all = stops(now_);
    const PageImage* p = pages_->get(keys(now_)[0]);
    if (all.empty() || !p) return;
    const Stop& s = all[std::min(std::max(now_.stop, 0), (int)all.size() - 1)];
    toScale_ = s.scale * zoomOf(now_);
    float x = s.area.x + s.area.w / 2.f, y = s.area.y + s.area.h / 2.f;
    toX_ = std::min(std::max(x + now_.u, 0.f), (float)p->image.w);
    toY_ = std::min(std::max(y + now_.v, 0.f), (float)p->image.h);
    now_.u = toX_ - x;
    now_.v = toY_ - y;
    if (jump || app.performance()) {
        camX_ = toX_;
        camY_ = toY_;
        camScale_ = toScale_;
    }
}

bool Reader::tapPanel(int x, int y) {
    const PageImage* p = pages_->get(keys(now_)[0]);
    if (!p || !p->err.empty()) return false;
    const int w = p->small.w, h = p->small.h;
    x = (x - (kBottomW - w) / 2) * p->image.w / w;
    y = (y - (kScreenH - h) / 2) * p->image.h / h;
    const std::vector<Stop>& all = stops(now_);
    for (size_t i = 0; i < all.size(); i++) {
        const Box& b = all[i].area;
        if (x < b.x || y < b.y || x >= b.x + b.w || y >= b.y + b.h) continue;
        now_.stop = (int)i;
        now_.u = now_.v = 0;
        aimCamera(false);
        app.sound.play(Sfx::Move);
        return true;
    }
    return false;
}

// Puts the page in the middle sideways and leaves its height alone. In panel view, pressing
// again goes back to the panel.
void Reader::centre() {
    if (now_.view == kPanels) {
        const std::vector<Stop>& all = stops(now_);
        const PageImage* p = pages_->get(keys(now_)[0]);
        if (all.empty() || !p) return;
        const Box& b = all[std::min(std::max(now_.stop, 0), (int)all.size() - 1)].area;
        const float middle = p->image.w / 2.f;
        now_.u = fabsf(toX_ - middle) < 1 ? 0 : middle - (b.x + b.w / 2.f);
        aimCamera(false);
    } else {
        now_.u = 0;
        clampMove(now_);
    }
    app.sound.play(Sfx::Toggle);
}

// ---- Lens
PageKey Reader::lensKey(int page) const {
    return {page, {Target::MaxWidth, app.performance() || plat::console().smallMemory ? 800 : 1200, 0,
                   now_.view == kBook ? Order::Sideways : Order::Upright, 1}, 'b'};
}

// Which page lies under a point of the bottom screen, and where that page is drawn.
bool Reader::spot(int tx, int ty, int& page, Place& at) const {
    const int u = tx + (kTopW - kBottomW) / 2, v = kScreenH - 1 - ty;
    auto hit = [&](const Place& p) { return u >= p.u && u < p.u + p.du && v >= p.v && v < p.v + p.dv; };
    for (auto& k : keys(now_)) {
        const PageImage* p = pages_->get(k);
        if (!p) p = pages_->similar(k);
        if (!p || !p->err.empty()) continue;
        if (now_.view == kPanels) {
            const int w = p->small.w, h = p->small.h;
            at = {&p->small, (kTopW - w) / 2, kScreenH - (kScreenH - h) / 2 - h, w, h};
            page = k.page;
            return hit(at);
        }
        std::vector<Place> all;
        addPlaces(all, now_, 0, 0);
        for (auto& q : all)
            if (q.image == &p->image && hit(q)) {
                at = q;
                page = k.page;
                return true;
            }
    }
    return false;
}

// Points the lens at what the stylus is on. A whole bubble is fitted to the screen if that still
// enlarges it enough; otherwise the view follows the stylus inside it.
void Reader::aimLens(bool jump) {
    const PageImage* p = pages_->get(lensKey(lensPage_));
    if (!p || !p->err.empty()) return;
    const bool side = now_.view == kBook;
    const int w = p->image.w, h = p->image.h, single = w > h ? w / 2 : w;
    const float u = lensX_ + (kTopW - kBottomW) / 2 + 0.5f, v = kScreenH - lensY_ - 0.5f;
    const float fu = (u - lensAt_.u) / lensAt_.du, fv = (v - lensAt_.v) / lensAt_.dv;
    const float x = std::min(std::max(side ? fv : fu, 0.f), 1.f) * w;
    const float y = std::min(std::max(side ? fu : 1 - fv, 0.f), 1.f) * h;
    Box& b = lensBox_;
    if (!b.w || x < b.x || y < b.y || x >= b.x + b.w || y >= b.y + b.h)
        if (!p->bubbles.find((int)x, (int)y, b)) b = {};
    const float screenW = side ? kScreenH : kTopW, screenH = side ? kTopW : kScreenH;
    // In panel view the page is already enlarged, so the lens has to go clearly beyond that.
    float now = 0;
    if (const PageImage* panel = now_.view == kPanels ? pages_->get(keys(now_)[0]) : nullptr)
        now = toScale_ * panel->image.w / w * 1.35f;
    const float least = std::min(std::max(800.f / single, now), 1600.f / single), most = std::max(1280.f / single, least);
    const float s = b.w ? std::min(std::max(std::min(screenW / b.w, screenH / b.h), least), most) : least * 1.15f;
    auto aim = [](float at, int from, int size, float see) {
        if (size <= see) return from + size / 2.f;
        return std::min(std::max(at, from + see / 2), from + size - see / 2);
    };
    eyeToScale_ = s;
    eyeToX_ = b.w ? aim(x, b.x, b.w, screenW / s) : aim(x, 0, w, screenW / s);
    eyeToY_ = b.w ? aim(y, b.y, b.h, screenH / s) : aim(y, 0, h, screenH / s);
    if (jump || !lensReady_ || app.performance()) {
        eyeX_ = eyeToX_;
        eyeY_ = eyeToY_;
        eyeScale_ = eyeToScale_;
    }
    lensReady_ = true;
}

// The page is fetched as soon as the stylus lands, so it is usually ready once the lens opens.
int Reader::holdLens(const Input& in) {
    if (!in.touch) {
        const bool was = lens_;
        lens_ = false;
        return was ? kBoth : kNothing;
    }
    if (!lens_) {
        int page;
        if (dragged_ || plat::nowMs() - touchedAt_ < 220 || !spot(startX_, startY_, page, lensAt_)) return kNothing;
        if (page != lensPage_) {
            lensPage_ = page;
            request();
        }
        lens_ = true;
        lensReady_ = false;
        lensBox_ = {};
        app.sound.play(Sfx::Move);
    } else if (in.tx == lensX_ && in.ty == lensY_) {
        return kNothing;
    }
    lensX_ = in.tx;
    lensY_ = in.ty;
    aimLens(false);
    return kBoth;
}

// Circle Pad and stylus, plus the two D-pad directions that don't turn pages.
int Reader::move(const Input& in) {
    const uint32_t held = in.held & ~in.stick;
    float mx = in.sx * fabsf(in.sx) * 9, my = in.sy * fabsf(in.sy) * 9;  // towards right and up
    if (now_.view == kBook) mx += (held & kRight ? 6 : 0) - (held & kLeft ? 6 : 0);
    else my += ((held & kUp ? 1 : 0) - (held & kDown ? 1 : 0)) * (now_.view == kScroll ? 14 : 6);
    if (in.touch) {
        if (!touching_) {
            touching_ = true;
            dragged_ = false;
            startX_ = lastX_ = in.tx;
            startY_ = lastY_ = in.ty;
            touchedAt_ = plat::nowMs();
            fling_ = speed_ = 0;
            Place at;
            int page;
            if (spot(in.tx, in.ty, page, at) && page != lensPage_) {
                lensPage_ = page;
                request();
            }
        }
        if (!lens_ && abs(in.tx - startX_) + abs(in.ty - startY_) > 6) dragged_ = true;
        const int dirty = holdLens(in);
        if (lens_) return dirty;
        if (dragged_) {  // the page follows the stylus
            speed_ = speed_ * 0.5f + (in.ty - lastY_) * 0.5f;
            mx -= in.tx - lastX_;
            my += in.ty - lastY_;
            lastX_ = in.tx;
            lastY_ = in.ty;
        }
    } else if (touching_) {
        touching_ = false;
        if (lens_) return holdLens(in);
        if (dragged_ && now_.view == kScroll && fabsf(speed_) > 2) fling_ = speed_;
        if (!dragged_ && now_.view == kPanels && pages_->get(keys(now_)[0])) {
            const int w = pages_->get(keys(now_)[0])->small.w, right = (kBottomW + w) / 2;
            if (right <= 260 && centreButton(right).has(startX_, startY_)) {
                centre();
                return kBoth;
            }
        }
        if (!dragged_ && now_.view == kPanels && tapPanel(startX_, startY_)) return kBoth;
    }
    if (mx == 0 && my == 0) return kNothing;
    if (now_.view == kPanels) {
        float x = toX_, y = toY_;
        now_.u += mx / toScale_;
        now_.v -= my / toScale_;
        aimCamera(false);
        return x != toX_ || y != toY_ ? kBoth : kNothing;
    }
    Shot was = now_;
    now_.u -= mx;
    now_.v -= my;
    clampMove(now_);
    stripMoved(was);
    return was.page != now_.page || lroundf(was.u) != lroundf(now_.u) || lroundf(was.v) != lroundf(now_.v) ? kBoth : kNothing;
}

// Scroll view: once another page reaches the top, load around it and remember it.
void Reader::stripMoved(const Shot& was) {
    if (now_.view != kScroll) return;
    if (now_.page != was.page) {
        request();
        suspend();
        if (++turns_ % 5 == 0) app.progress.save();
        numberAt_ = plat::nowMs();
        number_ = true;
    } else if (!layout(now_).exact) {
        request();  // a page came into view
    }
}

int Reader::animate() {
    int dirty = kNothing;
    if (fling_ != 0) {
        Shot was = now_;
        now_.v -= fling_;
        clampMove(now_);
        stripMoved(was);
        fling_ *= 0.94f;
        if (fabsf(fling_) < 0.5f || now_.view != kScroll || (was.v == now_.v && was.page == now_.page)) fling_ = 0;
        dirty = kBoth;
    }
    if (slide_ != 0) {
        app.ease(slide_, 0, 0.35f);
        if (fabsf(slide_) < 0.012f) slide_ = 0;
        dirty = kBoth;
    }
    if (lens_ && lensReady_) {
        if (fabsf(eyeToX_ - eyeX_) + fabsf(eyeToY_ - eyeY_) < 0.6f) {
            if (eyeX_ != eyeToX_ || eyeY_ != eyeToY_) dirty |= kTop;
            eyeX_ = eyeToX_;
            eyeY_ = eyeToY_;
        }
        if (app.ease(eyeX_, eyeToX_, 0.45f)) dirty |= kTop;
        if (app.ease(eyeY_, eyeToY_, 0.45f)) dirty |= kTop;
        if (app.ease(eyeScale_, eyeToScale_, 0.45f)) dirty |= kTop;
    }
    if (now_.view == kPanels) {
        if (fabsf(toX_ - camX_) + fabsf(toY_ - camY_) < 0.6f) {
            if (camX_ != toX_ || camY_ != toY_) dirty |= kTop;
            camX_ = toX_;
            camY_ = toY_;
        }
        if (app.ease(camX_, toX_)) dirty |= kTop;
        if (app.ease(camY_, toY_)) dirty |= kTop;
        if (app.ease(camScale_, toScale_)) dirty |= kTop;
    }
    return dirty;
}

// Everything that happens without a button: pages arriving, settings changing, animations.
int Reader::idle() {
    if (!pages_) return kNothing;
    int dirty = kNothing;
    const bool ltr = app.settings.leftToRight;
    if (ltr != seenLtr_ || app.wideTop() != seenWide_ || app.performance() != seenFast_) {  // changed in the settings menu
        seenLtr_ = ltr;
        seenWide_ = app.wideTop();
        seenFast_ = app.performance();
        stopsPage_ = -1;
        go(now_, 0);
        dirty = kBoth;
    }
    if (pages_->poll()) {
        if (now_.view == kBook && spreads_.empty() && pages_->widePages()) {
            spreads_ = makeSpreads(*pages_->widePages(), shifted_);
            now_.page = spreadOf(now_).page();
        }
        arrive();
        request();
        if (lens_ && !lensReady_) aimLens(true);
        if (!waiting_) {
            Shot was = now_;
            clampMove(now_);
            stripMoved(was);
            dirty = kBoth;
        }
        // Long strips, such as webtoons, open as one strip.
        if (!checkedTall_ && !waiting_ && layout(now_).main) {
            checkedTall_ = true;
            const ImageInfo& i = layout(now_).main->info;
            if (now_.view != kScroll && layout(now_).main->err.empty() && i.srcH > i.srcW * 5 / 2) {
                Shot to = now_;
                to.view = kScroll;
                to.zoom = to.stop = 0;
                go(to, 0);
                app.toast("Long strip: opened in Scroll view", App::kQuiet);
                dirty = kBoth;
            }
        }
    }
    if (number_ && plat::nowMs() - numberAt_ > 1500) {
        number_ = false;
        dirty |= kBottom;
    }
    if (waiting_ && !slow_ && plat::nowMs() - since_ > 350) {
        slow_ = true;
        dirty |= kBottom;
    }
    if (!waiting_ && now_.view == kScroll) {  // a page in view still loading
        const bool missing = !layout(now_).exact;
        if (!missing) since_ = plat::nowMs();
        if (missing != slow_ && (!missing || plat::nowMs() - since_ > 350)) {
            slow_ = missing;
            dirty |= kBottom;
        }
    }
    return waiting_ ? dirty : dirty | animate();
}

int Reader::update(const Input& in) {
    if (!pages_) {
        if (!in.down) return kNothing;
        app.sound.play(Sfx::Back);
        app.pop();
        return kBoth;
    }
    const int dirty = idle();
    const bool ltr = app.settings.leftToRight;
    if (in.down & ~in.stick) fling_ = 0;

    // The Circle Pad only ever moves the page; the D-pad turns it. Held sideways, the D-pad's
    // down is the reader's left.
    const uint32_t down = in.down & ~in.stick;
    const bool book = now_.view == kBook;
    const uint32_t left = book ? kDown : kLeft, right = book ? kUp : kRight;
    if (down & kB) {
        leave();
        return kBoth;
    }
    if (down & kStart) {
        app.sound.play(Sfx::Open);
        menu();
        return kBoth;
    }
    if (down & ((ltr ? right : left) | kR | kA)) return dirty | turn(1, down & kR);
    if (down & ((ltr ? left : right) | kL)) return dirty | turn(-1, down & kL);
    if (down & (kY | kSelect)) {
        app.sound.play(Sfx::Toggle);
        if (down & kY) setView((now_.view + 1) % kViews);
        else if (book) shiftPairs();
        else if (!waiting_) centre();
        return kBoth;
    }
    if (waiting_) return dirty;
    if (down & kX) {
        app.sound.play(Sfx::Toggle);
        cycleZoom();
        return kBoth;
    }
    return dirty | move(in);
}

// ---- Drawing
void Reader::pill(Canvas& c, const std::string& text) {
    int w = textWidth(bodyFont, text);
    c.blend({(320 - w) / 2 - 12, 206, w + 24, 26}, kInk, 225);
    c.text(bodyFont, (320 - w) / 2, 209, text, kWhite);
}

void Reader::addPlaces(std::vector<Place>& out, const Shot& s, float u, float v) const {
    for (Place p : layout(s).places) {
        p.u += kTopW / 2 + (int)lroundf(s.u + u);
        p.v += kCanvasH / 2 + (int)lroundf(s.v + v);
        out.push_back(p);
    }
}

void Reader::drawProblem(Canvas& c, const std::string& err) {
    size_t cut = err.find('\n');
    c.text(titleFont, 16, 60, err.substr(0, cut), kWhite);
    c.text(bodyFont, 16, 96, fitText(bodyFont, err.substr(cut + 1), 288), kGray);
    c.text(bodyFont, 16, 118, "Turn the page to skip it", kGray);
}

void Reader::drawPanels(Canvas& top, Canvas& c) {
    Layout l = layout(now_);
    if (!l.main || !l.err.empty()) {
        if (top.active()) drawPlaces(top.pixels(), true, wide(), {});
        c.fill({0, 0, 320, 240}, kBlack);
        drawProblem(c, l.err);
        return;
    }
    if (top.active()) drawCamera(top.pixels(), wide(), l.main->image, camX_, camY_, camScale_);
    if (!c.active()) return;
    const int n = (int)stops(now_).size();
    const int w = l.main->small.w, h = l.main->small.h;
    const int x0 = (kBottomW - w) / 2, y0 = (kScreenH - h) / 2;
    drawPlaces(c.pixels(), false, false, {{&l.main->small, (kTopW - kBottomW) / 2 + x0, kScreenH - y0 - h, w, h}});
    // What the top screen shows stays bright, the rest is dimmed.
    const float k = (float)w / l.main->image.w, seeW = kTopW / toScale_ / 2, seeH = kScreenH / toScale_ / 2;
    const int x = std::max(x0, x0 + (int)((toX_ - seeW) * k)), x1 = std::min(x0 + w, x0 + (int)((toX_ + seeW) * k));
    const int y = std::max(y0, y0 + (int)((toY_ - seeH) * k)), y1 = std::min(y0 + h, y0 + (int)((toY_ + seeH) * k));
    c.blend({x0, y0, w, y - y0}, kInk, 130);
    c.blend({x0, y1, w, y0 + h - y1}, kInk, 130);
    c.blend({x0, y, x - x0, y1 - y}, kInk, 130);
    c.blend({x1, y, x0 + w - x1, y1 - y}, kInk, 130);
    const Color a = app.theme().accent;
    c.fill({x, y, x1 - x, 2}, a);
    c.fill({x, y1 - 2, x1 - x, 2}, a);
    c.fill({x, y, 2, y1 - y}, a);
    c.fill({x1 - 2, y, 2, y1 - y}, a);
    if (x0 < 60) return;
    c.text(bodyFont, 8, 10, "Page", kGray);
    c.text(titleFont, 8, 28, std::to_string(now_.page + 1), kWhite);
    c.text(bodyFont, x0 + w + 10, 10, "Panel", kGray);
    c.text(titleFont, x0 + w + 10, 28, std::to_string(now_.stop + 1) + "/" + std::to_string(std::max(1, n)), kWhite);
    const Rect r = centreButton(x0 + w);
    c.fill(r, app.theme().accent);
    c.fill({r.x + 2, r.y + 2, r.w - 4, r.h - 4}, kInk);
    for (int i = 0; i < 2; i++) {
        const char* line = i ? "SELECT" : "Centre";
        c.text(bodyFont, r.x + (r.w - textWidth(bodyFont, line)) / 2, r.y + 3 + i * 18, line, i ? kGray : kWhite);
    }
}

void Reader::draw(Canvas& top, Canvas& c) {
    if (!pages_) {
        top.fill({0, 0, 400, 240}, kBlack);
        c.fill({0, 0, 320, 240}, kBlack);
        c.text(titleFont, 16, 60, "Can't open this book", kWhite);
        c.text(bodyFont, 16, 96, fitText(bodyFont, err_, 288), kGray);
        c.text(bodyFont, 16, 118, "Press any button to go back", kGray);
        return;
    }
    const Shot& s = waiting_ ? old_ : now_;
    if (s.view == kPanels && !waiting_) {
        drawPanels(top, c);
    } else {
        std::vector<Place> all;
        std::string problem;
        if (s.view != kPanels) {
            // The new page pushes the old one out, in the direction the pages really turn.
            const bool big = s.view == kBig;
            const float span = (app.settings.leftToRight ? 1 : -1) * (big ? 400.f : 480.f);
            const float in = slide_ * span, out = in - dir_ * span;
            if (slide_ != 0) addPlaces(all, old_, big ? out : 0, big ? 0 : out);
            addPlaces(all, s, big ? in : 0, big ? 0 : in);
            problem = layout(s).err;
        }
        if (top.active()) drawPlaces(top.pixels(), true, wide(), all);
        if (c.active()) drawPlaces(c.pixels(), false, false, all);
        if (!problem.empty()) drawProblem(c, problem);
    }
    if (lens_ && lensReady_) {
        const PageImage* p = pages_->get(lensKey(lensPage_));
        if (p && top.active()) drawCamera(top.pixels(), wide(), p->image, eyeX_, eyeY_, eyeScale_);
        if (p && c.active() && lensBox_.w) {  // outlines the bubble on the bottom screen
            const Place& a = lensAt_;
            const Box& b = lensBox_;
            const bool side = now_.view == kBook;
            const float ku = (float)a.du / (side ? p->image.h : p->image.w), kv = (float)a.dv / (side ? p->image.w : p->image.h);
            const int x = a.u - (kTopW - kBottomW) / 2 + (int)((side ? b.y : b.x) * ku), w = (int)((side ? b.h : b.w) * ku);
            const int h = (int)((side ? b.w : b.h) * kv);
            const int y = side ? kScreenH - a.v - (int)(b.x * kv) - h : kScreenH - a.v - a.dv + (int)(b.y * kv);
            const Color k = app.theme().accent;
            c.fill({x, y, w, 2}, k);
            c.fill({x, y + h - 2, w, 2}, k);
            c.fill({x, y, 2, h}, k);
            c.fill({x + w - 2, y, 2, h}, k);
        }
    }
    if (!c.active()) return;
    if (!app.toastText().empty()) {
        pill(c, app.toastText());
    } else if (lens_ && !lensReady_) {
        pill(c, "Enlarging");
    } else if (now_.view == kScroll && !waiting_ && number_) {
        pill(c, "Page " + std::to_string(now_.page + 1) + " of " + std::to_string(pages_->count()));
    } else if (now_.view == kScroll && !waiting_ && slow_ && !layout(now_).exact) {
        pill(c, "Loading");
    } else if (waiting_ && slow_) {
        bool sorting = now_.view == kBook && spreads_.empty();
        pill(c, sorting ? "Pairing the pages" : "Loading page " + std::to_string(now_.page + 1));
    } else if (const PageImage* p = info_ && !waiting_ ? layout(now_).main : nullptr) {
        c.blend({0, 196, 320, 44}, kInk, 225);
        char t[96];
        snprintf(t, sizeof t, "Page %d of %d    %s %dx%d    %d KB", now_.page + 1, pages_->count(),
                 p->info.kind, p->info.srcW, p->info.srcH, p->kb);
        c.text(bodyFont, 10, 198, t, kWhite);
        snprintf(t, sizeof t, "Read %d ms    Decode %d ms    800px %s", p->readMs, p->decodeMs,
                 app.wideTop() ? "on" : "off");
        c.text(bodyFont, 10, 217, t, kGray);
    }
}
}  // namespace

Screen* makeReader(App& app, const std::string& path, uint64_t key) {
    return new Reader(app, path, key);
}
