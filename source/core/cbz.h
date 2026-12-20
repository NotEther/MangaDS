#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Reads pages from a CBZ (ZIP) file. Pages are in natural reading order.
class Cbz {
public:
    Cbz() = default;
    ~Cbz() { close(); }
    Cbz(const Cbz&) = delete;
    Cbz& operator=(const Cbz&) = delete;

    bool open(const std::string& path, std::string& err);
    void close();
    size_t pageCount() const { return pages_.size(); }
    const std::string& pageName(size_t i) const { return pages_[i].name; }
    bool readPage(size_t i, std::vector<uint8_t>& out, std::string& err, bool checkCrc = false);
    // The first bytes of a page, enough to read its dimensions.
    bool peekPage(size_t i, size_t bytes, std::vector<uint8_t>& out);
    const std::string& comment() const { return comment_; }
    bool readInfo(std::vector<uint8_t>& out);  // ComicInfo.xml, if the file has one

private:
    struct Entry {
        std::string name;
        uint32_t packed, size, offset, crc;
        uint16_t method, flags;
    };
    bool read(const Entry& e, std::vector<uint8_t>& out, std::string& err, bool checkCrc);

    int f_ = -1;  // plain file handle: stdio would fetch pages 1 KB at a time
    uint32_t fileSize_ = 0;
    std::vector<Entry> pages_, info_;
    std::string comment_;
};
