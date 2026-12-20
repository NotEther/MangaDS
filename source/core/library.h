#pragma once
// Files and folders under /manga. Paths always use '/' and never end in one.
#include <cstdint>
#include <string>
#include <vector>

struct Item {
    std::string name;  // shown name, without .cbz
    std::string path;
    bool folder = false;
    uint64_t size = 0;
    uint64_t key = 0;       // identifies a book by file name and size, so moving it keeps progress
    int books = 0;          // folders: books directly inside
    std::string coverPath;  // the book itself, or a folder's first book
};

uint64_t bookKey(const std::string& path, uint64_t size);
uint64_t fileSize(const std::string& path);
bool exists(const std::string& path);
std::string baseName(const std::string& path);
std::string parentOf(const std::string& path);

// Folders first, then books, both in natural order.
std::vector<Item> listFolder(const std::string& dir);
void listAllFolders(const std::string& dir, int depth, std::vector<std::string>& out);

// Removes characters the SD card cannot store. May return an empty string.
std::string cleanName(const std::string& name);

// These put the new path in out, or explain the problem in err.
bool createFolder(const std::string& parent, const std::string& name, std::string& out,
                  std::string& err);
bool moveInto(const std::string& path, const std::string& dir, std::string& out, std::string& err);
bool renameItem(const Item& item, const std::string& name, std::string& out, std::string& err);
