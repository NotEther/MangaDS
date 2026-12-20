#include "pages.h"
#include "core/view.h"
#include "platform.h"
#include <algorithm>
#include <tuple>

static auto order(const PageKey& k) {
    return std::make_tuple(k.page, (int)k.target.kind, k.target.a, k.target.b, (int)k.target.order,
                           k.target.dense, k.panels);
}
bool PageKey::operator<(const PageKey& o) const { return order(*this) < order(o); }

static bool has(const std::vector<PageKey>& v, const PageKey& k) {
    for (auto& x : v)
        if (order(x) == order(k)) return true;
    return false;
}

Pages* Pages::open(const std::string& path, uint64_t key, std::string& err) {
    std::unique_ptr<Pages> p(new Pages);
    p->id_ = key;
    return p->book_.open(path, err) ? p.release() : nullptr;
}

void Pages::want(const std::vector<PageKey>& keys, const std::vector<PageKey>& keep) {
    {
        plat::Guard g;
        wanted_ = keys;
        for (auto it = ready_.begin(); it != ready_.end();)
            if (has(keys, it->first) || has(keep, it->first)) ++it;
            else it = ready_.erase(it);
    }
    plat::wake();
}

const PageImage* Pages::get(const PageKey& key) {
    plat::Guard g;
    auto it = ready_.find(key);
    return it == ready_.end() ? nullptr : it->second.get();
}

const PageImage* Pages::similar(const PageKey& key) {
    plat::Guard g;
    const PageImage* best = nullptr;
    for (auto& r : ready_)
        if (r.first.page == key.page && r.first.target.order == key.target.order &&
            (!best || r.second->image.w > best->image.w))
            best = r.second.get();
    return best;
}

bool Pages::poll() {
    plat::Guard g;
    bool f = fresh_;
    fresh_ = false;
    return f;
}

const std::vector<bool>* Pages::widePages() {
    plat::Guard g;
    return (int)wide_.size() == count() ? &wide_ : nullptr;
}

void Pages::measure() {
    {
        plat::Guard g;
        measuring_ = true;
    }
    plat::wake();
}

void Pages::close() {
    closed_ = true;
    ready_.clear();
    wanted_.clear();
}

bool Pages::busy() const {
    if (fresh_ || (measuring_ && (int)wide_.size() < count())) return true;
    for (auto& w : wanted_)
        if (!ready_.count(w)) return true;
    return false;
}

bool Pages::work() {
    PageKey k = {};
    bool scan = false;
    int at = 0;
    {
        plat::Guard g;
        if (closed_) return false;
        at = (int)wide_.size();
        scan = measuring_ && at < count();
        if (!scan) {
            auto it = std::find_if(wanted_.begin(), wanted_.end(),
                                   [this](const PageKey& w) { return !ready_.count(w); });
            if (it == wanted_.end()) return false;
            k = *it;
        }
    }
    std::vector<uint8_t> data;
    if (scan) {  // in small steps, so leaving the book is never held up
        std::vector<bool> some;
        for (int i = at; i < std::min(count(), at + 24); i++) {
            int w = 0, h = 0;
            bool ok = book_.peekPage(i, 2048, data) && imageSize(data, w, h);
            if (!ok) ok = book_.peekPage(i, 128 * 1024, data) && imageSize(data, w, h);
            some.push_back(ok && w > h);
        }
        plat::Guard g;
        wide_.insert(wide_.end(), some.begin(), some.end());
        if ((int)wide_.size() == count()) fresh_ = true;
        return true;
    }

    std::unique_ptr<PageImage> p(new PageImage);
    double t = plat::nowMs();
    bool ok = book_.readPage(k.page, data, p->err);
    p->readMs = (int)(plat::nowMs() - t);
    p->kb = (int)(data.size() / 1024);
    t = plat::nowMs();
    if (ok) ok = decodeImage(data, k.target, p->image, p->info, p->err);
    if (!ok && p->err.empty()) p->err = "Cannot show this page";
    if (ok && k.panels == 'b') {
        p->bubbles.load(p->image);
    } else if (ok && k.panels) {
        p->panels = findPanels(p->image, k.panels == 'l');
        int w, h;
        targetSize({Target::Fit, kBottomW, kScreenH}, p->info.srcW, p->info.srcH, w, h);
        shrinkTo(p->image, w, h, p->small);
    }
    p->decodeMs = (int)(plat::nowMs() - t);
    log(k, *p);
    plat::Guard g;
    if (has(wanted_, k)) {
        ready_[k] = std::move(p);
        fresh_ = true;
    }
    return true;
}

void Pages::log(const PageKey& k, const PageImage& p) const {
    std::string path = std::string(plat::kDataDir) + "/timings.csv";
    FILE* f = fopen(path.c_str(), "a");
    if (!f) return;
    fprintf(f, "%08x,%d,%s,%d,%d,%d,%d,%d,%dx%d,%s\n", (unsigned)id_, k.page + 1, p.info.kind, p.info.srcW,
            p.info.srcH, p.kb, p.readMs, p.decodeMs, p.image.w, p.image.h, p.err.c_str());
    fclose(f);
}
