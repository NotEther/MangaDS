// Cover shelf: folders and books on the bottom screen, details on the top one.
#include "../core/library.h"
#include "app.h"
#include <algorithm>
#include <cstdlib>
#include <set>

namespace {
const int kCols = 5, kCellW = 62, kCellH = 90, kLeftPad = 8, kTopPad = 5;
const int kViewY = 26, kViewH = 184, kFootY = 210;
const int kPanel = 168;  // where the slanted cover panel ends on the top screen
const Color kInk = {18, 32, 42};

class Library : public Screen {
public:
    explicit Library(App& app) : Screen(app), dir_(plat::kMangaDir) { refresh(""); }
    int update(const Input& in) override;
    void draw(Canvas& top, Canvas& bottom) override;
    bool music() const override { return true; }

private:
    const Item* current() const { return items_.empty() ? nullptr : &items_[sel_]; }
    std::vector<std::string> chosen() const;
    void refresh(const std::string& select);
    void enter(const std::string& dir, const std::string& select, int from);
    void select(int i, bool follow);
    void open();
    void toggleMark();
    void newFolder(const std::vector<std::string>& thenMove);
    void moveTo(const std::vector<std::string>& books, const std::string& dir);
    void options();
    void pickFolder(const std::vector<std::string>& books);
    void rename();
    void shrink(const std::vector<std::string>& books);
    void shrinkCustom(const std::vector<std::string>& books);
    void shrinkWith(const std::vector<std::string>& books, ShrinkOptions opt);
    int touch(const Input& in);
    int maxScroll() const;
    void drawTile(Canvas& c, int i, int x, int y);
    void drawTop(Canvas& c);

    std::string dir_;
    std::vector<Item> items_;
    std::set<std::string> marks_;
    int sel_ = 0;
    float scroll_ = 0, scrollTo_ = 0, curX_ = 0, curY_ = 0, slideIn_ = 0, wipe_ = 1;
    uint64_t panelKey_ = 0, oldKey_ = 0;
    std::string panelPath_, oldPath_;
    ShrinkOptions custom_ = {480, 60};
    bool touching_ = false, dragged_ = false;
    int startX_ = 0, startY_ = 0, lastY_ = 0;
};

int Library::maxScroll() const {
    int rows = ((int)items_.size() + kCols - 1) / kCols;
    return std::max(0, rows * kCellH + kTopPad - kViewH);
}

std::vector<std::string> Library::chosen() const {
    if (!marks_.empty()) return std::vector<std::string>(marks_.begin(), marks_.end());
    const Item* it = current();
    if (!it) return {};
    if (!it->folder) return {it->path};
    std::vector<std::string> out;
    for (const Item& in : listFolder(it->path))
        if (!in.folder) out.push_back(in.path);
    return out;
}

void Library::refresh(const std::string& want) {
    app.worker.clearQueue();
    app.worker.trim();
    items_ = listFolder(dir_);
    std::set<std::string> still;
    int found = std::min(sel_, std::max(0, (int)items_.size() - 1));
    for (size_t i = 0; i < items_.size(); i++) {
        if (items_[i].path == want) found = (int)i;
        if (marks_.count(items_[i].path)) still.insert(items_[i].path);
    }
    marks_.swap(still);
    select(found, true);
}

void Library::select(int i, bool follow) {
    sel_ = i;
    if (follow) {
        int y = i / kCols * kCellH;
        if (y < scrollTo_) scrollTo_ = (float)y;
        if (y + kCellH + kTopPad > scrollTo_ + kViewH) scrollTo_ = (float)(y + kCellH + kTopPad - kViewH);
    }
    scrollTo_ = std::min(std::max(scrollTo_, 0.f), (float)maxScroll());
    const Item* it = current();
    uint64_t key = it ? it->key : 0;
    if (key != panelKey_) {
        oldKey_ = panelKey_;
        oldPath_ = panelPath_;
        panelKey_ = key;
        panelPath_ = it ? it->coverPath : "";
        wipe_ = 0;
    }
}

void Library::enter(const std::string& dir, const std::string& want, int from) {
    dir_ = dir;
    marks_.clear();
    sel_ = 0;
    scroll_ = scrollTo_ = 0;
    refresh(want);
    scroll_ = scrollTo_;
    curX_ = (float)(sel_ % kCols * kCellW);
    curY_ = (float)(sel_ / kCols * kCellH);
    slideIn_ = (float)from;
}

void Library::open() {
    const Item* it = current();
    if (!it) return;
    app.sound.play(Sfx::Open);
    if (it->folder) {
        std::string path = it->path;
        enter(path, "", 320);
    } else {
        app.worker.clearQueue();
        app.push(makeReader(app, it->path, it->key));
    }
}

void Library::toggleMark() {
    const Item* it = current();
    if (!it || it->folder) return;
    app.sound.play(Sfx::Toggle);
    if (!marks_.erase(it->path)) marks_.insert(it->path);
}

void Library::moveTo(const std::vector<std::string>& books, const std::string& dir) {
    int moved = 0;
    std::string err, out;
    for (auto& b : books) moved += moveInto(b, dir, out, err);
    marks_.clear();
    refresh("");
    if (!err.empty()) app.toast(err, App::kProblem);
    else app.toast("Moved " + countText(moved, "book"));
}

void Library::newFolder(const std::vector<std::string>& thenMove) {
    std::string name, path, err;
    if (!plat::askText("Folder name", "", name)) return;
    if (!createFolder(dir_, name, path, err)) {
        app.toast(err, App::kProblem);
    } else if (!thenMove.empty()) {
        moveTo(thenMove, path);
        refresh(path);
    } else {
        refresh(path);
        app.toast("Folder created");
    }
}

void Library::rename() {
    const Item* it = current();
    std::string name, path, err;
    if (!it || !plat::askText("New name", it->name, name)) return;
    Item old = *it;
    if (!renameItem(old, name, path, err)) {
        app.toast(err, App::kProblem);
        return;
    }
    if (!old.folder) {
        uint64_t key = bookKey(path, old.size);
        app.progress.rekey(old.key, key);
        app.progress.save();
        Worker::rekeyCache(old.key, key);
    }
    refresh(path);
    app.toast("Renamed");
}

void Library::pickFolder(const std::vector<std::string>& books) {
    std::vector<std::string> folders;
    std::string root = plat::kMangaDir;
    listAllFolders(root, 4, folders);
    std::vector<Sheet::Row> rows;
    rows.push_back({"+ New folder", [this, books] { newFolder(books); }, nullptr});
    if (dir_ != root) rows.push_back({"Library (no folder)", [this, books, root] { moveTo(books, root); }, nullptr});
    for (auto& f : folders)
        if (f != dir_)
            rows.push_back({f.substr(root.size() + 1), [this, books, f] { moveTo(books, f); }, nullptr});
    app.push(new Sheet(app, "Move " + countText((int)books.size(), "book"), "", rows));
}

void Library::shrink(const std::vector<std::string>& books) {
    if (books.empty()) {
        app.toast("This folder has no books", App::kProblem);
        return;
    }
    // Expected sizes, as far as the page counts are known from the covers.
    int pages = 0;
    bool known = true;
    uint64_t size = 0;
    for (auto& b : books) {
        uint64_t bytes = fileSize(b);
        const Cover* c = app.worker.thumb(bookKey(b, bytes), b);
        size += bytes;
        if (c && c->pages) pages += c->pages;
        else known = false;
    }
    if (!known) pages = 0;
    std::vector<Sheet::Row> rows;
    for (const ShrinkLevel& l : kLevels) {
        ShrinkOptions o;
        o.width = l.width;
        o.quality = l.quality;
        uint64_t guess = pages > 0 && l.pageKb ? (uint64_t)pages * l.pageKb * 1024 : 0;
        std::string hint = guess && guess < size ? "\xc2\xb7 " + std::to_string((guess + 524288) >> 20) + " MB" : "";
        if (guess && guess < size && guess < 2u << 20) hint = "\xc2\xb7 " + sizeText(guess);
        rows.push_back({l.name, [this, books, o] { shrinkWith(books, o); }, nullptr, nullptr, hint});
    }
    rows.push_back({"Custom", [this, books] { shrinkCustom(books); }, nullptr});
    app.push(new Sheet(app, "Make smaller", pages > 0 ? "Now " + sizeText(size) + ". The sizes below are estimates." : "From gentle to strong.", rows));
}

void Library::shrinkCustom(const std::vector<std::string>& books) {
    static const int widths[] = {0, 800, 640, 560, 480, 400}, qualities[] = {90, 80, 70, 60, 50, 40, 30};
    ShrinkOptions& o = custom_;
    auto step = [](int& v, const int* list, int n) {
        int i = 0;
        while (i < n && list[i] != v) i++;
        v = list[i + 1 < n ? i + 1 : 0];
    };
    app.push(new Sheet(app, "Custom", "",
                       {{"Page width", [&o, step] { step(o.width, widths, 6); },
                         [&o] { return o.width ? std::to_string(o.width) + " px" : std::string("Keep"); }},
                        {"Picture quality", [&o, step] { step(o.quality, qualities, 7); }, [&o] { return std::to_string(o.quality); }},
                        {"Colour pages", [&o] { o.gray = !o.gray; }, [&o] { return std::string(o.gray ? "Black and white" : "Keep colour"); }},
                        {"Start", [this, books] { shrinkWith(books, custom_); }, nullptr}}));
}

void Library::shrinkWith(const std::vector<std::string>& books, ShrinkOptions opt) {
    auto go = [this, books, opt](bool replace) {
        ShrinkOptions o = opt;
        o.replace = replace;
        app.push(makeShrink(app, books, o, [this] {
            marks_.clear();
            refresh("");
        }));
    };
    app.push(new Sheet(app, "Keep the originals?",
                       "Replacing deletes each original from the SD card after its small copy is checked.",
                       {{"Keep both", [go] { go(false); }, nullptr},
                        {"Replace originals", [go] { go(true); }, nullptr},
                        {"Cancel", nullptr, nullptr}}));
}

void Library::options() {
    const Item* it = current();
    if (!it) return;
    std::vector<std::string> books = chosen();
    std::vector<Sheet::Row> rows;
    std::string title = it->name;
    if (!marks_.empty()) {
        title = countText((int)marks_.size(), "book") + " marked";
    } else {
        rows.push_back({"Open", [this] { open(); }, nullptr});
        rows.push_back({"Rename", [this] { rename(); }, nullptr});
    }
    if (!marks_.empty() || !it->folder)
        rows.push_back({"Move to folder", [this, books] { pickFolder(books); }, nullptr});
    rows.push_back({"Make smaller", [this, books] { shrink(books); }, nullptr});
    if (!marks_.empty()) rows.push_back({"Clear marks", [this] { marks_.clear(); }, nullptr});
    app.push(new Sheet(app, title, "", rows));
}

int Library::touch(const Input& in) {
    if (in.touch) {
        if (!touching_) {
            touching_ = true;
            dragged_ = false;
            startX_ = in.tx;
            startY_ = lastY_ = in.ty;
        }
        if (startY_ >= kViewY && startY_ < kFootY) {
            if (abs(in.ty - startY_) > 6) dragged_ = true;
            if (dragged_ && in.ty != lastY_) {
                scrollTo_ = std::min(std::max(scrollTo_ + lastY_ - in.ty, 0.f), (float)maxScroll());
                scroll_ = scrollTo_;
                lastY_ = in.ty;
                return kBottom;
            }
        }
        return kNothing;
    }
    if (!touching_) return kNothing;
    touching_ = false;
    if (dragged_) return kNothing;
    if (startY_ >= kFootY) {
        app.sound.play(Sfx::Open);
        if (startX_ < 107) options();
        else if (startX_ < 213) newFolder({});
        else app.push(makeSettings(app));
        return kBoth;
    }
    if (startY_ < kViewY) return kNothing;
    int col = (startX_ - kLeftPad + 3) / kCellW;
    int row = (int)(startY_ - kViewY - kTopPad + scroll_) / kCellH, i = row * kCols + col;
    if (startX_ < kLeftPad - 3 || col >= kCols || i >= (int)items_.size()) return kNothing;
    if (i == sel_) {
        open();
    } else {
        select(i, true);
        app.sound.play(Sfx::Move);
    }
    return kBoth;
}

int Library::update(const Input& in) {
    int dirty = kNothing, n = (int)items_.size(), old = sel_;
    if (in.down & kA) { open(); return kBoth; }
    if (in.down & kB) {
        if (!marks_.empty() || dir_ != plat::kMangaDir) app.sound.play(Sfx::Back);
        if (!marks_.empty()) {
            marks_.clear();
        } else if (dir_ != plat::kMangaDir) {
            std::string child = dir_;
            enter(parentOf(dir_), child, -320);
        }
        return kBoth;
    }
    if (in.down & (kX | kStart)) app.sound.play(Sfx::Open);
    if (in.down & kX) { options(); return kBoth; }
    if (in.down & kY) { toggleMark(); dirty |= kBottom; }
    if (in.down & kSelect) { newFolder({}); return kBoth; }
    if (in.down & kStart) { app.push(makeSettings(app)); return kBoth; }
    if (n) {
        int to = sel_;
        if (in.repeat & kRight) to = std::min(n - 1, to + 1);
        if (in.repeat & kLeft) to = std::max(0, to - 1);
        if (in.repeat & kUp && to >= kCols) to -= kCols;
        if (in.repeat & kDown && to / kCols < (n - 1) / kCols) to = std::min(n - 1, to + kCols);
        if (in.down & kR) to = std::min(n - 1, to + kCols * 2);
        if (in.down & kL) to = std::max(0, to - kCols * 2);
        if (to != sel_) {
            select(to, true);
            app.sound.play(Sfx::Move);
        }
    }
    std::string dirBefore = dir_;
    dirty |= touch(in);
    if (sel_ != old || dir_ != dirBefore) dirty |= kBoth;

    if (app.ease(scroll_, scrollTo_)) dirty |= kBottom;
    if (app.ease(curX_, (float)(sel_ % kCols * kCellW), 0.4f)) dirty |= kBottom;
    if (app.ease(curY_, (float)(sel_ / kCols * kCellH), 0.4f)) dirty |= kBottom;
    if (app.ease(slideIn_, 0)) dirty |= kBottom;
    // The new cover wipes in once it has loaded.
    if (wipe_ < 1 && (panelPath_.empty() || app.worker.cover(panelKey_, panelPath_)))
        if (app.ease(wipe_, 1, 0.25f)) dirty |= kTop;
    return dirty;
}

// ---- Drawing
void letters(Canvas& c, const std::string& name, Rect r, const Theme& t) {
    c.fill(r, t.tone);
    size_t n = 1;
    while (n < name.size() && ((unsigned char)name[n] & 0xc0) == 0x80) n++;
    std::string first = name.substr(0, n);
    const Font& f = titleFor(first);
    c.text(f, r.x + (r.w - textWidth(f, first)) / 2, r.y + r.h / 2 - 14, first, t.dim);
}

void Library::drawTile(Canvas& c, int i, int x, int y) {
    const Theme& t = app.theme();
    const Item& it = items_[i];
    const Cover* cover = app.worker.thumb(it.key, it.coverPath);
    bool ready = cover && !cover->bad;
    if (it.folder) {
        Color paper = App::tint(it.name);
        c.fill({x, y, 28, 8}, paper);
        c.fill({x, y + 6, kThumbW, kThumbH - 6}, paper);
        Rect window = {x + 4, y + 10, kThumbW - 8, 48};
        if (ready) {
            Rect seen = {window.x, std::max(window.y, kViewY), window.w, 0};
            seen.h = std::min(window.y + window.h, kFootY) - seen.y;
            c.clip(seen);
            c.image(x, y + 8, kThumbW, kThumbH, cover->pixels.data());
            c.clip({0, kViewY, 320, kViewH});
        } else {
            c.blend(window, kInk, 50);
        }
        c.text(bodyFont, x + 4, y + 59, fitText(bodyFont, it.name, kThumbW - 6), kInk);
        return;
    }
    if (ready) c.image(x, y, kThumbW, kThumbH, cover->pixels.data());
    else letters(c, it.name, {x, y, kThumbW, kThumbH}, t);
    const Progress::Mark* m = app.progress.find(it.key);
    if (m && m->pages > 0) {
        int done = std::max(2, kThumbW * (m->page + 1) / m->pages);
        c.fill({x, y + kThumbH - 5, kThumbW, 5}, kInk);
        c.fill({x, y + kThumbH - 4, std::min(done, kThumbW), 4}, t.misprint);
    }
    if (marks_.count(it.path)) {
        c.blend({x, y, kThumbW, kThumbH}, t.accent, 90);
        c.fill({x + kThumbW - 20, y, 20, 20}, t.accent);
        for (int k = 0; k < 4; k++) c.fill({x + kThumbW - 16 + k, y + 9 + k, 2, 3}, {255, 255, 255});
        for (int k = 0; k < 7; k++) c.fill({x + kThumbW - 12 + k, y + 12 - k, 2, 3}, {255, 255, 255});
    }
}

void Library::drawTop(Canvas& c) {
    const Theme& t = app.theme();
    const Item* it = current();
    c.fill({0, 0, 400, 240}, t.bg);
    c.halftone({190, 90, 210, 150}, t.tone);

    const int x = kPanel + 18, w = 400 - x - 10;
    if (!it) {
        bool root = dir_ == plat::kMangaDir;
        c.slantFill(0, kPanel, t.tone);
        c.slantFill(kPanel, kPanel + 5, t.accent);
        c.text(titleFont, x, 40, root ? "No manga yet" : "Empty folder", t.text);
        int y = 76;
        for (auto& line : wrapText(bodyFont, root ? "Copy .cbz files to the /manga folder on your SD card, then open MangaDS again."
                                                  : "Go back, mark books with Y, then press X to move them here.", w, 5)) {
            c.text(bodyFont, x, y, line, t.dim);
            y += 19;
        }
        return;
    }

    auto panel = [&](uint64_t key, const std::string& path, int edge) {
        const Cover* cover = path.empty() ? nullptr : app.worker.cover(key, path);
        if (cover && !cover->bad) c.slantImage(edge, kCoverW, kCoverH, cover->pixels.data());
        else c.slantFill(0, edge, t.tone);
        return cover;
    };
    if (wipe_ < 1) panel(oldKey_, oldPath_, kPanel);
    int edge = (int)(kPanel * wipe_);
    const Cover* cover = wipe_ > 0 ? panel(panelKey_, panelPath_, edge) : nullptr;
    if (wipe_ > 0 && wipe_ < 1) c.slantFill(edge, edge + 5, t.accent);
    c.slantFill(kPanel, kPanel + 5, it->folder ? App::tint(it->name) : t.accent);

    int y = 18;
    const Font& f = titleFor(it->name);
    for (auto& line : wrapText(f, it->name, w, 4)) {
        c.text(f, x, y, line, t.text);
        y += 27;
    }
    y += 6;
    if (it->folder) {
        c.text(bodyFont, x, y, it->books ? countText(it->books, "book") : "No books inside", t.dim);
        return;
    }
    std::string info = sizeText(it->size);
    if (cover && cover->pages) info = countText(cover->pages, "page") + " \xc2\xb7 " + info;
    c.text(bodyFont, x, y, info, t.dim);
    if (cover && cover->shrunk) c.text(bodyFont, x, y + 19, "Small version", t.dim);
    if (cover && cover->bad && !cover->pages) {
        c.text(bodyFont, x, y + 19, "This file can't be read", t.accent);
        return;
    }

    const Progress::Mark* m = app.progress.find(it->key);
    if (m && m->pages > 0) {
        bool done = m->page + 1 >= m->pages;
        c.text(bodyFont, x - 8, 192, done ? "Finished" : "Page " + std::to_string(m->page + 1) + " of " +
                                            std::to_string(m->pages), t.text);
        drawDots(c, x - 4, 222, 20, m->page + 1, m->pages, t.accent, t.dim);
    } else {
        c.text(bodyFont, x - 8, 212, "Not started", t.dim);
    }
}

void Library::draw(Canvas& top, Canvas& c) {
    const Theme& t = app.theme();
    drawTop(top);

    c.fill({0, 0, 320, 240}, t.bg);
    c.clip({0, kViewY, 320, kViewH});
    int ox = kLeftPad + (int)slideIn_, oy = kViewY + kTopPad - (int)scroll_;
    if (!items_.empty()) {
        int x = ox + (int)curX_ - 4, y = oy + (int)curY_ - 4;
        c.fill({x + 3, y + 3, kThumbW + 8, kThumbH + 8}, t.misprint);
        c.fill({x, y, kThumbW + 8, kThumbH + 8}, t.accent);
    }
    // Last to first, so the top left covers are requested last and load first.
    for (int i = (int)items_.size() - 1; i >= 0; i--) {
        int y = oy + i / kCols * kCellH;
        if (y > kFootY || y + kThumbH < kViewY) continue;
        drawTile(c, i, ox + i % kCols * kCellW, y);
    }
    c.unclip();
    if (maxScroll() > 0) {
        int h = kViewH * kViewH / (maxScroll() + kViewH);
        c.fill({317, kViewY + (int)((kViewH - h) * scroll_ / maxScroll()), 2, h}, t.dim);
    }

    // Header: where you are, or the latest message.
    c.fill({0, 0, 320, 24}, t.raised);
    if (!app.toastText().empty()) {
        if (app.toastIsProblem()) c.fill({0, 0, 320, 24}, t.accent);
        c.text(bodyFont, 10, 2, fitText(bodyFont, app.toastText(), 300),
               app.toastIsProblem() ? Color{255, 255, 255} : t.accent);
    } else {
        bool root = dir_ == plat::kMangaDir;
        std::string right = marks_.empty() ? "" : std::to_string(marks_.size()) + " marked";
        if (right.empty()) right = std::to_string(items_.size());
        int rw = textWidth(bodyFont, right), x = 10;
        if (!root) {
            c.fill({0, 0, 6, 24}, App::tint(baseName(dir_)));
            c.text(bodyFont, x, 2, "B", t.accent);
            x += 16;
        }
        c.text(bodyFont, x, 2, fitText(bodyFont, root ? "Library" : baseName(dir_), 290 - rw - x), t.text);
        c.text(bodyFont, 310 - rw, 2, right, marks_.empty() ? t.dim : t.accent);
    }

    // Footer buttons, divided by the same slant as the cover panel.
    c.fill({0, kFootY, 320, 30}, t.raised);
    static const char* const keys[3] = {"X", "SELECT", "START"};
    static const char* const names[3] = {"Options", "Folder+", "Settings"};
    for (int i = 0; i < 3; i++) {
        int x = i * 320 / 3;
        int kw = textWidth(bodyFont, keys[i]), w = kw + 6 + textWidth(bodyFont, names[i]);
        c.text(bodyFont, x + (107 - w) / 2, kFootY + 5, keys[i], t.accent);
        c.text(bodyFont, x + (107 - w) / 2 + kw + 6, kFootY + 5, names[i], t.text);
        if (i)
            for (int k = 0; k < 30; k++) c.fill({x + 1 - k / 10, kFootY + k, 2, 1}, t.bg);
    }
}
}  // namespace

Screen* makeLibrary(App& app) { return new Library(app); }

Screen* makeSettings(App& app) {
    auto toggle = [&app](bool Settings::*field) {
        return [&app, field] {
            app.settings.*field = !(app.settings.*field);
            app.settings.save();
        };
    };
    auto show = [&app](bool Settings::*field, const char* on, const char* off) {
        return [&app, field, on, off] { return std::string(app.settings.*field ? on : off); };
    };
    auto nextMode = [&app] {
        app.settings.mode = (app.settings.mode + 1) % 3;
        app.settings.save();
    };
    auto mode = [&app]() -> std::string {
        const char* name = app.performance() ? "Performance" : "Standard";
        return app.settings.mode ? name : std::string("Auto: ") + name;
    };
    auto wide = [&app]() -> std::string {
        if (!plat::console().wide) return "Not on 2DS";
        if (app.performance()) return "Standard mode only";
        return app.settings.wide ? "800 px" : "400 px";
    };
    auto toggleWide = [&app] {
        if (!plat::console().wide || app.performance()) return;
        app.settings.wide = !app.settings.wide;
        app.settings.save();
    };
    return new Sheet(app, "Settings", std::string("Console: ") + plat::console().name,
                     {{"Theme", toggle(&Settings::light), show(&Settings::light, "Light", "Dark")},
                      {"Animations", toggle(&Settings::animate), show(&Settings::animate, "On", "Off")},
                      {"Next page", toggle(&Settings::leftToRight), show(&Settings::leftToRight, "Right", "Left (manga)")},
                      {"Music", nullptr, nullptr, &app.settings.music},
                      {"Sounds", nullptr, nullptr, &app.settings.sounds},
                      {"Mode", nextMode, mode},
                      {"Top screen", toggleWide, wide},
                      {"Quit MangaDS", [&app] { app.quit = true; }, nullptr}});
}
