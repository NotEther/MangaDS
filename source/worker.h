#pragma once
// Background work: loads covers while you browse, and shrinks books.
#include "core/shrink.h"
#include "pages.h"
#include <map>
#include <memory>
#include <utility>
#include <vector>

const int kThumbW = 56, kThumbH = 80, kCoverW = 168, kCoverH = 240;

struct Cover {
    bool bad = false;
    int pages = 0;
    bool shrunk = false;
    std::vector<uint16_t> pixels;  // RGB565, row by row
};

class Worker {
public:
    void start();
    void stop();

    // Return null until ready; call again later.
    const Cover* thumb(uint64_t key, const std::string& path) { return get(key, path, false); }
    const Cover* cover(uint64_t key, const std::string& path) { return get(key, path, true); }
    bool poll();  // true if something new arrived
    void clearQueue();
    bool loading();  // something is still being prepared
    void trim();  // frees covers when many have piled up
    static void rekeyCache(uint64_t from, uint64_t to);
    static void dropCache(uint64_t key);

    // Pages of the open book come before covers. The worker owns and deletes the book.
    void attach(Pages* pages);
    void detach();

    void startShrink(const std::vector<std::string>& paths, const ShrinkOptions& opt);
    bool shrinking();
    int shrinkIndex();
    std::vector<ShrinkResult> results;  // read only once shrinking() is false
    ShrinkProgress progress;

private:
    typedef std::pair<uint64_t, bool> Id;  // key, large
    struct Request {
        Id id;
        std::string path;
    };
    const Cover* get(uint64_t key, const std::string& path, bool large);
    static void entry(void* self) { ((Worker*)self)->run(); }
    void run();

    std::map<Id, std::unique_ptr<Cover>> ready_;  // main thread only
    // Shared with the thread; guarded by plat::lock().
    std::vector<Request> queue_;
    std::vector<std::pair<Id, std::unique_ptr<Cover>>> finished_;
    std::vector<std::string> jobs_;
    Pages* pages_ = nullptr;
    std::vector<std::unique_ptr<Pages>> trash_;
    ShrinkOptions options_;
    Id busy_{0, false};
    int index_ = 0;
    bool shrinking_ = false, quit_ = false, running_ = false;
};
