#pragma once
// Settings and reading progress, kept as small text files in /3ds/MangaDS.
#include <cstdint>
#include <map>
#include <set>

struct Settings {
    bool light = false, animate = true, leftToRight = false, wide = false;
    int view = 0, zoom = 0;     // view: big page, book, panels, scroll; zoom: big page only
    int music = 2, sounds = 3;  // 0-5
    int hinted = 0;             // how many of the reader's tips have been shown
    int mode = 0;               // 0 picks by console, 1 standard, 2 performance
    void load();
    void save() const;
};

class Progress {
public:
    struct Mark {
        int page = 0, pages = 0;
        std::set<int> shifted;  // book view: where page pairs were moved by one
    };
    void load();
    void save();
    const Mark* find(uint64_t key) const;
    void set(uint64_t key, int page, int pages);
    void setShifted(uint64_t key, const std::set<int>& shifted);
    void rekey(uint64_t from, uint64_t to);  // after a rename or shrink

private:
    std::map<uint64_t, Mark> marks_;
    bool changed_ = false;
};
