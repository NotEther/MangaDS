// Shows progress while books are made smaller, then a summary.
#include "../core/library.h"
#include "app.h"

namespace {
class Shrink : public Screen {
public:
    Shrink(App& app, const std::vector<std::string>& books, const ShrinkOptions& opt,
           std::function<void()> done)
        : Screen(app), books_(books), opt_(opt), done_(done) {
        plat::keepAwake(true);
        app.worker.startShrink(books, opt);
    }

    int update(const Input& in) override {
        if (finished_) {
            bool tap = wasTouching_ && !in.touch;
            wasTouching_ = in.touch;
            if (!(in.down & (kA | kB)) && !tap) return kNothing;
            app.pop();
            done_();
            return kBoth;
        }
        if (in.down & kB) {
            app.worker.progress.cancel = true;
            stopping_ = true;
        }
        if (!app.worker.shrinking()) {
            finish();
            return kBoth;
        }
        int page = app.worker.progress.page, book = app.worker.shrinkIndex();
        if (page == page_ && book == book_ && !in.down) return kNothing;
        page_ = page;
        book_ = book;
        return kBoth;
    }

    bool music() const override { return true; }

    void draw(Canvas& top, Canvas& c) override {
        const Theme& t = app.theme();
        top.fill({0, 0, 400, 240}, t.bg);
        top.halftone({0, 60, 400, 180}, t.tone);
        c.fill({0, 0, 320, 240}, t.bg);
        if (finished_) {
            drawSummary(top, c);
            return;
        }
        int pages = app.worker.progress.pages, n = (int)books_.size();
        bool checking = pages && page_ >= pages;
        top.text(titleFont, 24, 40, stopping_ ? "Stopping" : "Making smaller", t.text);
        int y = 78;
        for (auto& line : wrapText(bodyFont, name(books_[book_]), 350, 2)) {
            top.text(bodyFont, 24, y, line, t.dim);
            y += 19;
        }
        // A 35 x 6 block of print dots fills up page by page.
        int dots = pages ? (int)((int64_t)page_ * 210 / pages) : 0;
        for (int i = 0; i < 210; i++)
            top.dot(29 + i % 35 * 10, 140 + i / 35 * 10, i < dots ? 8 : 3, i < dots ? t.accent : t.dim);
        top.text(bodyFont, 24, 206, !pages ? "Opening" : checking ? "Checking the new file"
                 : "Page " + std::to_string(page_) + " of " + std::to_string(pages), t.text);
        c.text(bodyFont, 16, 20, "Book " + std::to_string(book_ + 1) + " of " + std::to_string(n), t.text);
        y = 44;
        for (auto& line : wrapText(bodyFont, "Keep the 3DS open and charged. Stopping leaves the current book as it was.", 288, 3)) {
            c.text(bodyFont, 16, y, line, t.dim);
            y += 19;
        }
        c.text(bodyFont, 16, 206, "B", t.accent);
        c.text(bodyFont, 30, 206, "Stop", t.text);
    }

private:
    static std::string name(const std::string& path) {
        std::string n = baseName(path);
        return n.substr(0, n.size() - 4);
    }

    void finish() {
        finished_ = true;
        app.sound.play(Sfx::Done);
        plat::keepAwake(false);
        for (const ShrinkResult& r : app.worker.results) {
            if (r.newPath.empty()) continue;
            made_++;
            before_ += r.before;
            after_ += r.after;
            uint64_t from = bookKey(r.path, r.before), to = bookKey(r.newPath, r.after);
            if (opt_.replace) {
                app.progress.rekey(from, to);
                Worker::dropCache(from);
            } else if (const Progress::Mark* m = app.progress.find(from)) {
                app.progress.set(to, m->page, m->pages);
            }
        }
        app.progress.save();
    }

    void drawSummary(Canvas& top, Canvas& c) {
        const Theme& t = app.theme();
        top.text(titleFont, 24, 40, made_ ? countText(made_, "book") + " made smaller" : "Nothing changed", t.text);
        if (made_) {
            std::string line = sizeText(before_) + " is now " + sizeText(after_);
            top.text(titleFont, 24, 90, line, t.accent);
            top.text(bodyFont, 24, 126, opt_.replace ? "Saved " + sizeText(before_ - after_) + " on the SD card"
                                                     : "The originals are still on the SD card", t.dim);
        }
        int y = 14, left = 0;
        for (const ShrinkResult& r : app.worker.results) {
            if (r.note.empty()) continue;
            if (y > 160) {
                left++;
                continue;
            }
            c.text(bodyFont, 16, y, fitText(bodyFont, name(r.path), 288), t.text);
            c.text(bodyFont, 16, y + 17, fitText(bodyFont, r.note, 288), t.accent);
            y += 40;
        }
        if (left) c.text(bodyFont, 16, y, "and " + std::to_string(left) + " more", t.dim);
        c.text(bodyFont, 16, 206, "A", t.accent);
        c.text(bodyFont, 30, 206, "Back to the library", t.text);
    }

    std::vector<std::string> books_;
    ShrinkOptions opt_;
    std::function<void()> done_;
    int page_ = 0, book_ = 0, made_ = 0;
    uint64_t before_ = 0, after_ = 0;
    bool finished_ = false, stopping_ = false, wasTouching_ = false;
};
}  // namespace

Screen* makeShrink(App& app, const std::vector<std::string>& books, const ShrinkOptions& opt,
                   std::function<void()> done) {
    return new Shrink(app, books, opt, done);
}
