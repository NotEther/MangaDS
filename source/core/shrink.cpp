#include "shrink.h"
#include "cbz.h"
#include "image.h"
#include "library.h"
#include "natsort.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <zlib.h>

static const char* const kTag = "MangaDS width ";
static const char* const kQualityTag = " quality ";
static const char* const kLosslessTag = "MangaDS lossless";
static const char* const kPart = ".mds-part";  // unfinished new file
static const char* const kOld = ".mds-old";    // the original, until the new file is in place

int shrunkWidth(const std::string& c) {
    std::string tag = kTag;
    return c.compare(0, tag.size(), tag) == 0 ? atoi(c.c_str() + tag.size()) : 0;
}

const ShrinkLevel kLevels[kShrinkLevels] = {
    {"No quality loss", 0, 0, 0}, {"Sharp", 800, 82, 195},    {"Good", 640, 78, 140},
    {"Balanced", 640, 55, 101},     {"Small", 480, 65, 73},    {"Tiny", 400, 50, 45},
};

// True when making this book smaller again would only cost quality.
static bool alreadyDone(const std::string& c, const ShrinkOptions& o) {
    const int width = shrunkWidth(c);
    if (c.compare(0, strlen(kTag), kTag) != 0) return o.quality == 0 && c == kLosslessTag;
    if (o.quality == 0) return true;
    size_t q = c.find(kQualityTag);
    const int quality = q == std::string::npos ? 78 : atoi(c.c_str() + q + strlen(kQualityTag));
    const bool sameSize = o.width == 0 || (width && o.width >= width);
    return sameSize && o.quality >= quality && !o.gray;
}

// "Book (640px 78)" for "Book", and also for "Book (800px 82)".
static std::string copyName(const std::string& path, const ShrinkOptions& o) {
    std::string n = path.substr(0, path.size() - 4);
    size_t at = n.rfind(" (");
    if (at != std::string::npos && n.back() == ')') {
        std::string in = n.substr(at + 2, n.size() - at - 3);
        if (in == "small" || in == "lossless" || in.find("px ") != std::string::npos) n.resize(at);
    }
    if (o.quality == 0) return n + " (lossless).cbz";
    std::string size = o.width ? std::to_string(o.width) : "full ";
    return n + " (" + size + "px " + std::to_string(o.quality) + (o.gray ? " bw" : "") + ").cbz";
}

bool recoverShrink(const std::string& path) {
    if (hasExtension(path, kPart)) return remove(path.c_str()) == 0;
    if (!hasExtension(path, kOld)) return false;
    std::string book = path.substr(0, path.size() - std::string(kOld).size());
    if (exists(book)) return remove(path.c_str()) == 0;  // the checked copy made it into place
    return rename(path.c_str(), book.c_str()) == 0;
}

namespace {
// Writes an uncompressed ZIP; JPEG data would not compress further anyway.
class ZipWriter {
public:
    explicit ZipWriter(const std::string& path) : f_(fopen(path.c_str(), "wb")), ok_(f_) {
        if (f_) setvbuf(f_, nullptr, _IOFBF, 64 * 1024);
    }
    ~ZipWriter() {
        if (f_) fclose(f_);
    }

    bool add(const std::string& name, const std::vector<uint8_t>& data) {
        uint32_t crc = crc32(0, data.data(), data.size()), at = pos_;
        std::vector<uint8_t> common;  // fields shared by both kinds of header
        put(common, 20, 2);           // version needed
        put(common, 0x800, 2);        // UTF-8 names
        put(common, 0, 2);            // stored
        put(common, 0x00210000, 4);   // 1980-01-01
        put(common, crc, 4);
        put(common, data.size(), 4);
        put(common, data.size(), 4);
        put(common, name.size(), 2);
        put(common, 0, 2);

        std::vector<uint8_t> local;
        put(local, 0x04034b50, 4);
        local.insert(local.end(), common.begin(), common.end());
        write(local.data(), local.size());
        write(name.data(), name.size());
        write(data.data(), data.size());

        put(dir_, 0x02014b50, 4);
        put(dir_, 20, 2);
        dir_.insert(dir_.end(), common.begin(), common.end());
        put(dir_, 0, 10);  // comment length, disk, attributes
        put(dir_, at, 4);
        dir_.insert(dir_.end(), name.begin(), name.end());
        count_++;
        return ok_;
    }

    bool finish(const std::string& comment) {
        uint32_t at = pos_;
        write(dir_.data(), dir_.size());
        std::vector<uint8_t> e;
        put(e, 0x06054b50, 4);
        put(e, 0, 4);
        put(e, count_, 2);
        put(e, count_, 2);
        put(e, dir_.size(), 4);
        put(e, at, 4);
        put(e, comment.size(), 2);
        e.insert(e.end(), comment.begin(), comment.end());
        write(e.data(), e.size());
        if (f_ && fclose(f_) != 0) ok_ = false;
        f_ = nullptr;
        return ok_;
    }

private:
    static void put(std::vector<uint8_t>& v, uint32_t x, int bytes) {
        for (int i = 0; i < bytes; i++) v.push_back(i < 4 ? (uint8_t)(x >> (i * 8)) : 0);
    }
    void write(const void* p, size_t n) {
        if (ok_ && n && fwrite(p, 1, n, f_) != n) ok_ = false;
        pos_ += n;
    }

    FILE* f_;
    bool ok_;
    uint32_t pos_ = 0, count_ = 0;
    std::vector<uint8_t> dir_;
};

bool writeSmaller(Cbz& in, const std::string& part, const ShrinkOptions& opt, ShrinkProgress& pr,
                  std::string& err) {
    const char* const writeError = "Couldn't write to the SD card";
    ZipWriter out(part);
    std::vector<uint8_t> data, small;
    if (in.readInfo(data)) out.add("ComicInfo.xml", data);
    for (size_t i = 0; i < in.pageCount(); i++) {
        if (pr.cancel) {
            err = "Stopped";
            return false;
        }
        if (!in.readPage(i, data, err)) {
            err = "Page " + std::to_string(i + 1) + " is damaged";
            return false;
        }
        Bitmap bmp;
        ImageInfo info;
        std::string ignored, name = in.pageName(i);
        bool better;
        if (opt.quality == 0)
            better = repackJpeg(data, small) && small.size() < data.size();
        else  // a tiny gain is not worth a second round of JPEG
            better = decodeImage(data, {Target::MaxWidth, opt.width ? opt.width : 16383, 0}, bmp, info, ignored) &&
                     encodeJpeg(bmp, opt.quality, opt.gray, small) && small.size() < data.size() / 20 * 19;
        // Pages that can't be decoded, or that wouldn't get smaller, are copied unchanged.
        if (better) {
            data.swap(small);
            if (!hasExtension(name, ".jpg") && !hasExtension(name, ".jpeg")) name += ".jpg";
        }
        if (!out.add(name, data)) {
            err = writeError;
            return false;
        }
        pr.page = (int)i + 1;
    }
    std::string tag = kLosslessTag;
    if (opt.quality) tag = kTag + std::to_string(opt.width) + kQualityTag + std::to_string(opt.quality);
    if (!out.finish(tag)) {
        err = writeError;
        return false;
    }
    return true;
}

bool checkCopy(const std::string& part, size_t pages) {
    Cbz z;
    std::string err;
    std::vector<uint8_t> data;
    if (!z.open(part, err) || z.pageCount() != pages) return false;
    for (size_t i = 0; i < pages; i++)
        if (!z.readPage(i, data, err, true)) return false;
    return true;
}
}  // namespace

ShrinkResult shrinkCbz(const std::string& path, const ShrinkOptions& opt, uint64_t freeBytes,
                       ShrinkProgress& pr) {
    ShrinkResult r;
    r.path = path;
    r.before = r.after = fileSize(path);
    pr.page = 0;
    pr.pages = 0;
    auto skip = [&](const char* why) {
        r.note = why;
        return r;
    };

    Cbz in;
    if (!in.open(path, r.note)) return r;
    if (alreadyDone(in.comment(), opt)) return skip("Already small");
    if (freeBytes < r.before + (4u << 20)) return skip("Not enough free space");
    std::string target = opt.replace ? path : copyName(path, opt);
    if (!opt.replace && exists(target)) return skip("This copy already exists");

    std::string part = path + kPart, old = path + kOld;
    size_t pages = in.pageCount();
    pr.pages = (int)pages;
    auto giveUp = [&](const char* why) {
        remove(part.c_str());
        return skip(why);
    };
    std::string err;
    if (!writeSmaller(in, part, opt, pr, err)) return giveUp(err.c_str());
    in.close();
    uint64_t after = fileSize(part);
    if (after >= r.before / 100 * (opt.quality ? 97 : 99)) return giveUp("No space to save");
    if (!checkCopy(part, pages)) return giveUp("The new file failed its check");

    if (opt.replace) {
        if (rename(path.c_str(), old.c_str()) != 0) return giveUp("Couldn't replace the original");
        if (rename(part.c_str(), path.c_str()) != 0) {
            rename(old.c_str(), path.c_str());
            return giveUp("Couldn't replace the original");
        }
        remove(old.c_str());
    } else if (rename(part.c_str(), target.c_str()) != 0) {
        return giveUp("Couldn't save the small copy");
    }
    r.after = after;
    r.newPath = target;
    return r;
}
