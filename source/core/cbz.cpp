#include "cbz.h"
#include "natsort.h"
#include "limits.h"
#include <algorithm>
#include <fcntl.h>
#include <unistd.h>
#include <zlib.h>

static const uint32_t kMaxPageBytes = 32u << 20;
static const uint32_t kMaxDirectoryBytes = 8u << 20;

static uint16_t u16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32le(const uint8_t* p) { return u16(p) | (uint32_t)u16(p + 2) << 16; }

static bool readAt(int f, uint32_t pos, void* out, size_t n) {
    if (lseek(f, (off_t)pos, SEEK_SET) < 0) return false;
    for (uint8_t* p = (uint8_t*)out; n;) {
        ssize_t got = read(f, p, n);
        if (got <= 0) return false;
        p += got;
        n -= got;
    }
    return true;
}

void Cbz::close() {
    if (f_ >= 0) ::close(f_);
    f_ = -1;
    pages_.clear();
    info_.clear();
    comment_.clear();
}

bool Cbz::open(const std::string& path, std::string& err) {
    close();
    auto fail = [&](const char* m) { err = m; close(); return false; };

    f_ = ::open(path.c_str(), O_RDONLY);
    if (f_ < 0) return fail("Cannot open file");
    int64_t size = lseek(f_, 0, SEEK_END);
    if (size < 0) return fail("Cannot read file size");
    if (size > 0x7fffffff) return fail("File is over 2 GB");
    if (size < 22) return fail("Not a valid CBZ (file too small)");
    fileSize_ = (uint32_t)size;

    // The end record is last, followed only by an optional comment of up to 64 KB.
    uint32_t tailLen = std::min<uint32_t>(fileSize_, 22 + 65535);
    std::vector<uint8_t> tail(tailLen);
    if (!readAt(f_, fileSize_ - tailLen, tail.data(), tailLen)) return fail("Cannot read file");
    const uint8_t* end = nullptr;
    for (int64_t i = (int64_t)tailLen - 22; i >= 0; i--)
        if (u32le(&tail[i]) == 0x06054b50) { end = &tail[i]; break; }
    if (!end) return fail("Not a valid CBZ (damaged, or really a CBR)");

    size_t commentMax = tail.data() + tail.size() - (end + 22);
    comment_.assign((const char*)end + 22, std::min<size_t>(u16(end + 20), commentMax));
    uint32_t count = u16(end + 10), dirSize = u32le(end + 12), dirPos = u32le(end + 16);
    if (count == 0xffff || dirPos == 0xffffffffu) return fail("ZIP64 files are not supported");
    if (dirSize > kMaxDirectoryBytes || (uint64_t)dirPos + dirSize > fileSize_)
        return fail("Damaged CBZ (bad file list)");

    std::vector<uint8_t> dir(dirSize);
    if (dirSize && !readAt(f_, dirPos, dir.data(), dirSize)) return fail("Cannot read file list");
    size_t p = 0;
    for (uint32_t n = 0; n < count; n++) {
        if (p + 46 > dir.size() || u32le(&dir[p]) != 0x02014b50)
            return fail("Damaged CBZ (bad file list)");
        const uint8_t* e = &dir[p];
        size_t nameLen = u16(e + 28), skip = 46 + nameLen + u16(e + 30) + u16(e + 32);
        if (p + skip > dir.size()) return fail("Damaged CBZ (bad file list)");
        Entry en;
        en.name.assign((const char*)e + 46, nameLen);
        std::replace(en.name.begin(), en.name.end(), '\\', '/');
        en.flags = u16(e + 8);
        en.method = u16(e + 10);
        en.crc = u32le(e + 16);
        en.packed = u32le(e + 20);
        en.size = u32le(e + 24);
        en.offset = u32le(e + 42);
        if (isPageName(en.name)) pages_.push_back(std::move(en));
        else if (en.name == "ComicInfo.xml") info_.push_back(std::move(en));
        p += skip;
    }
    if (pages_.empty()) return fail("No pages found in this CBZ");
    std::sort(pages_.begin(), pages_.end(),
              [](const Entry& a, const Entry& b) { return naturalLess(a.name, b.name); });
    return true;
}

bool Cbz::readPage(size_t i, std::vector<uint8_t>& out, std::string& err, bool checkCrc) {
    if (i >= pages_.size()) {
        err = "No such page";
        return false;
    }
    return read(pages_[i], out, err, checkCrc);
}

bool Cbz::peekPage(size_t i, size_t bytes, std::vector<uint8_t>& out) {
    out.clear();
    if (i >= pages_.size() || f_ < 0) return false;
    const Entry& e = pages_[i];
    if (e.flags & 1 || e.offset >= fileSize_) return false;
    // The header in front is short, so one read normally covers both.
    std::vector<uint8_t> raw(std::min<size_t>(bytes + 512, fileSize_ - e.offset));
    if (raw.size() < 30 || !readAt(f_, e.offset, raw.data(), raw.size()) || u32le(raw.data()) != 0x04034b50)
        return false;
    size_t skip = 30 + u16(&raw[26]) + u16(&raw[28]);
    if (skip >= raw.size()) return false;
    raw.erase(raw.begin(), raw.begin() + skip);
    if (raw.size() > e.packed) raw.resize(e.packed);
    if (raw.empty()) return false;
    if (e.method == 0) {
        out.swap(raw);
        return true;
    }
    out.resize(bytes);
    z_stream z = {};
    z.next_in = raw.data();
    z.avail_in = raw.size();
    z.next_out = out.data();
    z.avail_out = out.size();
    if (e.method != 8 || inflateInit2(&z, -MAX_WBITS) != Z_OK) return false;
    inflate(&z, Z_SYNC_FLUSH);
    out.resize(z.total_out);
    inflateEnd(&z);
    return !out.empty();
}

bool Cbz::readInfo(std::vector<uint8_t>& out) {
    std::string err;
    return !info_.empty() && read(info_[0], out, err, true);
}

bool Cbz::read(const Entry& e, std::vector<uint8_t>& out, std::string& err, bool checkCrc) {
    out.clear();
    auto fail = [&](const char* m) { err = m; out.clear(); return false; };
    if (f_ < 0) return fail("File is closed");
    if (e.flags & 1) return fail("Page is password protected");
    if (e.method != 0 && e.method != 8) return fail("Unsupported ZIP compression");
    if (e.size == 0 || e.size > kMaxPageBytes || e.packed > kMaxPageBytes)
        return fail("Page is empty or over 32 MB");
    if ((uint64_t)e.size + (e.method ? e.packed : 0) > memoryLimits.file)
        return fail("Page is too big for this console");
    if (!roomFor((uint64_t)e.size + (e.method ? e.packed : 0))) return fail("Not enough free memory for this page");

    uint8_t h[30];
    if ((uint64_t)e.offset + 30 > fileSize_ || !readAt(f_, e.offset, h, 30) ||
        u32le(h) != 0x04034b50)
        return fail("Damaged page header");
    uint64_t data = (uint64_t)e.offset + 30 + u16(h + 26) + u16(h + 28);
    if (data + e.packed > fileSize_) return fail("Page is cut off");

    if (e.method == 0) {
        if (e.packed != e.size) return fail("Damaged page");
        out.resize(e.size);
        if (!readAt(f_, (uint32_t)data, out.data(), e.size)) return fail("Cannot read page");
    } else {
        std::vector<uint8_t> packed(e.packed);
        if (e.packed == 0 || !readAt(f_, (uint32_t)data, packed.data(), e.packed))
            return fail("Cannot read page");
        out.resize(e.size);
        z_stream z = {};
        z.next_in = packed.data();
        z.avail_in = e.packed;
        z.next_out = out.data();
        z.avail_out = e.size;
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return fail("Out of memory");
        int r = inflate(&z, Z_FINISH);
        uint32_t got = z.total_out;
        inflateEnd(&z);
        if (r != Z_STREAM_END || got != e.size) return fail("Damaged page");
    }
    if (checkCrc && crc32(0, out.data(), out.size()) != e.crc) return fail("Page is corrupted");
    return true;
}
