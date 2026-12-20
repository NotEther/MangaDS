#pragma once
// Decoded pages of the open book, prepared ahead of time by the background thread.
#include "core/bubbles.h"
#include "core/cbz.h"
#include "core/image.h"
#include "core/panels.h"
#include <map>
#include <memory>

struct PageKey {
    int page;
    Target target;
    char panels;  // 'l' or 'r' to also find panels in that reading direction, 'b' for bubbles, else 0
    bool operator<(const PageKey& o) const;
};

struct PageImage {
    std::string err;  // empty when the page is fine
    Bitmap image;
    ImageInfo info;
    std::vector<Box> panels;
    Bitmap small;  // panel view: the whole page for the bottom screen
    mutable Bubbles bubbles;  // the lens; main thread only once the page is ready
    int readMs = 0, decodeMs = 0, kb = 0;
};

class Pages {
public:
    static Pages* open(const std::string& path, uint64_t key, std::string& err);
    int count() const { return (int)book_.pageCount(); }

    // Main thread. Loads `keys` in this order and frees everything not in keys or keep.
    void want(const std::vector<PageKey>& keys, const std::vector<PageKey>& keep);
    // Stays valid until the next want().
    const PageImage* get(const PageKey& key);
    const PageImage* similar(const PageKey& key);  // same page in another size
    bool poll();                                   // true if something new arrived
    void measure();                                // finds double-page pictures
    const std::vector<bool>* widePages();          // null until measure() is done

    bool work();   // background thread: does one step, false when idle
    // Called with plat::lock() held.
    void close();
    bool busy() const;

private:
    void log(const PageKey& k, const PageImage& p) const;
    Cbz book_;  // background thread only, apart from pageCount()
    uint64_t id_ = 0;
    // Guarded by plat::lock().
    std::map<PageKey, std::unique_ptr<PageImage>> ready_;
    std::vector<PageKey> wanted_;
    std::vector<bool> wide_;
    bool fresh_ = false, measuring_ = false, closed_ = false;
};
