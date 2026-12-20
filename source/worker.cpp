#include "worker.h"
#include "core/cbz.h"
#include "core/image.h"
#include "platform.h"
#include <algorithm>
#include <cstdio>

static const uint32_t kMagic = 0x3143444d;  // "MDC1"
struct Header {
    uint32_t magic;
    uint16_t pages, shrunk;
};

static std::string cacheFile(uint64_t key) {
    char n[40];
    snprintf(n, sizeof n, "/covers/%08x%08x", (unsigned)(key >> 32), (unsigned)key);
    return std::string(plat::kDataDir) + n;
}

void Worker::dropCache(uint64_t key) { remove(cacheFile(key).c_str()); }
void Worker::rekeyCache(uint64_t from, uint64_t to) {
    if (from != to) rename(cacheFile(from).c_str(), cacheFile(to).c_str());
}

static std::vector<uint16_t> to565(const Bitmap& b, int w, int h) {
    static const uint8_t dither[4] = {0, 4, 6, 2};  // hides the banding of 16-bit colour
    std::vector<uint16_t> out(w * h);
    int ox = (b.w - w) / 2;  // centred sideways, aligned to the top
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t* p = &b.rgb[((size_t)y * b.w + x + ox) * 3];
            int t = dither[(y & 1) * 2 + (x & 1)];
            int r = std::min(255, p[0] + t), g = std::min(255, p[1] + t / 2);
            int bl = std::min(255, p[2] + t);
            out[y * w + x] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | bl >> 3);
        }
    return out;
}

static bool readCache(uint64_t key, bool large, Cover& c) {
    FILE* f = fopen(cacheFile(key).c_str(), "rb");
    if (!f) return false;
    setvbuf(f, nullptr, _IONBF, 0);  // whole blocks, not 1 KB at a time
    const size_t small = kThumbW * kThumbH;
    Header h = {};
    c.pixels.resize(large ? kCoverW * kCoverH : small);
    bool ok = fread(&h, sizeof h, 1, f) == 1 && h.magic == kMagic &&
              (!large || fseek(f, small * 2, SEEK_CUR) == 0) &&
              fread(c.pixels.data(), 2, c.pixels.size(), f) == c.pixels.size();
    fclose(f);
    c.pages = h.pages;
    c.shrunk = h.shrunk;
    return ok;
}

static void writeCache(uint64_t key, const Header& h, const std::vector<uint16_t>& thumb,
                       const std::vector<uint16_t>& cover) {
    std::string path = cacheFile(key);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 &&
              fwrite(thumb.data(), 2, thumb.size(), f) == thumb.size() &&
              fwrite(cover.data(), 2, cover.size(), f) == cover.size();
    ok &= fclose(f) == 0;
    if (!ok) remove(path.c_str());
}

static void loadCover(uint64_t key, const std::string& path, bool large, Cover& c) {
    if (readCache(key, large, c)) return;
    c = Cover();
    c.bad = true;
    Cbz book;
    std::string err;
    std::vector<uint8_t> data;
    Bitmap big, small;
    ImageInfo info;
    if (!book.open(path, err)) return;
    c.pages = (int)book.pageCount();
    c.shrunk = shrunkWidth(book.comment()) != 0;
    if (!book.readPage(0, data, err) ||
        !decodeImage(data, {Target::Fill, kCoverW, kCoverH}, big, info, err))
        return;
    std::vector<uint8_t>().swap(data);
    small.w = std::max(kThumbW, (big.w * kThumbH + big.h - 1) / big.h);
    small.h = std::max(kThumbH, (big.h * kThumbW + big.w - 1) / big.w);
    RowScaler s(big.w, big.h, 3, small);
    for (int y = 0; y < big.h; y++) s.addRow(&big.rgb[(size_t)y * big.w * 3]);

    std::vector<uint16_t> t = to565(small, kThumbW, kThumbH), l = to565(big, kCoverW, kCoverH);
    writeCache(key, {kMagic, (uint16_t)c.pages, (uint16_t)c.shrunk}, t, l);
    c.bad = false;
    c.pixels.swap(large ? l : t);
}

void Worker::start() { running_ = plat::startWorker(entry, this); }

void Worker::stop() {
    if (!running_) return;
    {
        plat::Guard g;
        quit_ = true;
        progress.cancel = true;
    }
    plat::wake();
    plat::joinWorker();
    running_ = false;
    detach();
    trash_.clear();
}

void Worker::attach(Pages* pages) {
    detach();
    plat::Guard g;
    pages_ = pages;
}

void Worker::detach() {
    {
        plat::Guard g;
        if (!pages_) return;
        pages_->close();
        trash_.emplace_back(pages_);  // the thread may be inside it right now
        pages_ = nullptr;
    }
    plat::wake();
}

const Cover* Worker::get(uint64_t key, const std::string& path, bool large) {
    if (path.empty()) return nullptr;
    Id id(key, large);
    auto it = ready_.find(id);
    if (it != ready_.end()) return it->second.get();
    {
        plat::Guard g;
        if (busy_ == id) return nullptr;
        for (auto& q : queue_)
            if (q.id == id) return nullptr;
        for (auto& f : finished_)
            if (f.first == id) return nullptr;
        // Newest requests go first: they are what is on screen now.
        if (queue_.size() >= 40) queue_.erase(queue_.begin());
        queue_.push_back({id, path});
    }
    plat::wake();
    return nullptr;
}

bool Worker::poll() {
    plat::Guard g;
    bool any = !finished_.empty();
    for (auto& f : finished_) ready_[f.first] = std::move(f.second);
    finished_.clear();
    return any;
}

bool Worker::loading() {
    plat::Guard g;
    return !queue_.empty() || busy_.first || !finished_.empty() || (pages_ && pages_->busy());
}

void Worker::clearQueue() {
    plat::Guard g;
    queue_.clear();
}

void Worker::trim() {
    int large = 0;
    for (auto& r : ready_) large += r.first.second;
    if (ready_.size() > 400 || large > 24) ready_.clear();
}

void Worker::startShrink(const std::vector<std::string>& paths, const ShrinkOptions& opt) {
    {
        plat::Guard g;
        queue_.clear();
        jobs_ = paths;
        options_ = opt;
        results.clear();
        progress.cancel = false;
        progress.page = 0;
        progress.pages = 0;
        index_ = 0;
        shrinking_ = true;
    }
    plat::wake();
}

bool Worker::shrinking() {
    plat::Guard g;
    return shrinking_;
}

int Worker::shrinkIndex() {
    plat::Guard g;
    return index_;
}

void Worker::run() {
    for (;;) {
        Request r;
        bool haveCover = false, haveJobs = false;
        std::vector<std::string> jobs;
        std::vector<std::unique_ptr<Pages>> trash;
        Pages* pages;
        {
            plat::Guard g;
            if (quit_) return;
            pages = pages_;
            trash.swap(trash_);
        }
        trash.clear();
        if (pages && pages->work()) continue;
        {
            plat::Guard g;
            if (shrinking_) {
                haveJobs = true;
                jobs.swap(jobs_);
            } else if (!queue_.empty()) {
                haveCover = true;
                r = queue_.back();
                queue_.pop_back();
                busy_ = r.id;
            }
        }
        if (haveJobs) {
            std::vector<ShrinkResult> out;
            for (size_t i = 0; i < jobs.size() && !progress.cancel; i++) {
                {
                    plat::Guard g;
                    index_ = (int)i;
                }
                out.push_back(shrinkCbz(jobs[i], options_, plat::freeBytes(), progress));
            }
            plat::Guard g;
            results.swap(out);
            shrinking_ = false;
        } else if (haveCover) {
            std::unique_ptr<Cover> c(new Cover);
            loadCover(r.id.first, r.path, r.id.second, *c);
            plat::Guard g;
            finished_.emplace_back(r.id, std::move(c));
            busy_ = Id(0, false);
        } else {
            plat::wait();
        }
    }
}
