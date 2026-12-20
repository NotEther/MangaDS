#include "library.h"
#include "natsort.h"
#include "shrink.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <iterator>
#include <sys/stat.h>

uint64_t bookKey(const std::string& path, uint64_t size) {
    uint64_t h = 1469598103934665603ull;
    for (char c : baseName(path)) h = (h ^ (uint8_t)c) * 1099511628211ull;
    for (int i = 0; i < 8; i++) h = (h ^ (uint8_t)(size >> (i * 8))) * 1099511628211ull;
    return h;
}

uint64_t fileSize(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 ? (uint64_t)st.st_size : 0;
}

bool exists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

std::string baseName(const std::string& path) { return path.substr(path.find_last_of('/') + 1); }
std::string parentOf(const std::string& path) { return path.substr(0, path.find_last_of('/')); }

namespace {
struct Entry {
    std::string name;
    bool dir;
};

std::vector<Entry> readDir(const std::string& dir) {
    std::vector<Entry> out;
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d))
        if (e->d_name[0] != '.') out.push_back({e->d_name, e->d_type == DT_DIR});
    closedir(d);
    std::sort(out.begin(), out.end(),
              [](const Entry& a, const Entry& b) { return naturalLess(a.name, b.name); });
    return out;
}

bool moveTo(const std::string& from, const std::string& to, std::string& err) {
    if (from == to) return true;
    bool onlyCase = from.size() == to.size() && hasExtension(from, to.c_str());
    if (!onlyCase && exists(to)) {
        err = "That name is already taken";
        return false;
    }
    if (rename(from.c_str(), to.c_str()) != 0) {
        err = "Couldn't move " + baseName(from);
        return false;
    }
    return true;
}
}  // namespace

std::vector<Item> listFolder(const std::string& dir) {
    std::vector<Item> folders, books;
    std::vector<Entry> entries = readDir(dir);
    bool recovered = false;
    for (const Entry& e : entries)
        if (!e.dir) recovered |= recoverShrink(dir + "/" + e.name);
    if (recovered) entries = readDir(dir);

    for (const Entry& e : entries) {
        Item it;
        it.path = dir + "/" + e.name;
        it.name = e.name;
        if (e.dir) {
            it.folder = true;
            for (const Entry& in : readDir(it.path))
                if (!in.dir && hasExtension(in.name, ".cbz") && it.books++ == 0)
                    it.coverPath = it.path + "/" + in.name;
            if (it.books) it.key = bookKey(it.coverPath, fileSize(it.coverPath));
            folders.push_back(std::move(it));
        } else if (hasExtension(e.name, ".cbz")) {
            it.name.resize(it.name.size() - 4);
            it.size = fileSize(it.path);
            it.key = bookKey(it.path, it.size);
            it.coverPath = it.path;
            books.push_back(std::move(it));
        }
    }
    std::move(books.begin(), books.end(), std::back_inserter(folders));
    return folders;
}

void listAllFolders(const std::string& dir, int depth, std::vector<std::string>& out) {
    for (const Entry& e : readDir(dir)) {
        if (!e.dir) continue;
        std::string path = dir + "/" + e.name;
        out.push_back(path);
        if (depth > 1) listAllFolders(path, depth - 1, out);
    }
}

std::string cleanName(const std::string& name) {
    std::string out;
    for (char c : name)
        if ((unsigned char)c >= 32 && !strchr("\\/:*?\"<>|", c)) out += c;
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    size_t start = out.find_first_not_of(" .");
    return start == std::string::npos ? "" : out.substr(start);
}

bool createFolder(const std::string& parent, const std::string& name, std::string& out,
                  std::string& err) {
    std::string clean = cleanName(name);
    if (clean.empty()) {
        err = "That name can't be used";
        return false;
    }
    out = parent + "/" + clean;
    if (exists(out)) {
        err = "That name is already taken";
        return false;
    }
    if (mkdir(out.c_str(), 0777) != 0) {
        err = "Couldn't create the folder";
        return false;
    }
    return true;
}

bool moveInto(const std::string& path, const std::string& dir, std::string& out, std::string& err) {
    out = dir + "/" + baseName(path);
    return moveTo(path, out, err);
}

bool renameItem(const Item& item, const std::string& name, std::string& out, std::string& err) {
    std::string clean = cleanName(name);
    if (clean.empty()) {
        err = "That name can't be used";
        return false;
    }
    out = parentOf(item.path) + "/" + clean + (item.folder ? "" : ".cbz");
    return moveTo(item.path, out, err);
}
