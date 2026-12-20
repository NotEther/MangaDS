#include "store.h"
#include "platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static std::string file(const char* name) { return std::string(plat::kDataDir) + "/" + name; }

struct Field {
    const char* name;
    bool Settings::*flag;
    int Settings::*number;
    int most;
};
static const Field kFields[] = {
    {"light", &Settings::light, nullptr, 1},     {"animate", &Settings::animate, nullptr, 1},
    {"ltr", &Settings::leftToRight, nullptr, 1}, {"wide", &Settings::wide, nullptr, 1},
    {"hinted", nullptr, &Settings::hinted, 2},   {"view", nullptr, &Settings::view, 2},
    {"zoom", nullptr, &Settings::zoom, 2},       {"music", nullptr, &Settings::music, 5},
    {"sounds", nullptr, &Settings::sounds, 5},   {"mode", nullptr, &Settings::mode, 2},
};

void Settings::load() {
    FILE* f = fopen(file("settings.txt").c_str(), "r");
    if (!f) return;
    char line[64];
    while (fgets(line, sizeof line, f)) {
        char* space = strchr(line, ' ');
        if (!space) continue;
        *space = 0;
        int v = atoi(space + 1);
        for (auto& k : kFields)
            if (!strcmp(line, k.name) && v >= 0 && v <= k.most) {
                if (k.flag) this->*k.flag = v != 0;
                else this->*k.number = v;
            }
    }
    fclose(f);
}

void Settings::save() const {
    FILE* f = fopen(file("settings.txt").c_str(), "w");
    if (!f) return;
    for (auto& k : kFields)
        fprintf(f, "%s %d\n", k.name, k.flag ? (int)(this->*k.flag) : this->*k.number);
    fclose(f);
}

void Progress::load() {
    FILE* f = fopen(file("progress.txt").c_str(), "r");
    if (!f) f = fopen(file("progress.tmp").c_str(), "r");  // power was lost while saving
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char* p;
        uint64_t key = strtoull(line, &p, 16);
        Mark m;
        m.page = (int)strtol(p, &p, 10);
        m.pages = (int)strtol(p, &p, 10);
        for (char* end;; p = end) {
            long at = strtol(p, &end, 10);
            if (end == p) break;
            m.shifted.insert((int)at);
        }
        if (p - line > 18 && m.page >= 0 && m.page < m.pages) marks_[key] = m;
    }
    fclose(f);
}

void Progress::save() {
    if (!changed_) return;
    std::string tmp = file("progress.tmp"), real = file("progress.txt");
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return;
    bool ok = true;
    for (auto& m : marks_) {
        ok &= fprintf(f, "%08x%08x %d %d", (unsigned)(m.first >> 32), (unsigned)m.first,
                      m.second.page, m.second.pages) > 0;
        int room = 60;  // keeps every line within the buffer load() uses
        for (int at : m.second.shifted)
            if (room-- > 0) ok &= fprintf(f, " %d", at) > 0;
        ok &= fputc('\n', f) != EOF;
    }
    ok &= fclose(f) == 0;
    if (!ok) return;
    remove(real.c_str());
    if (rename(tmp.c_str(), real.c_str()) == 0) changed_ = false;
}

const Progress::Mark* Progress::find(uint64_t key) const {
    auto it = marks_.find(key);
    return it == marks_.end() ? nullptr : &it->second;
}

void Progress::set(uint64_t key, int page, int pages) {
    Mark& m = marks_[key];
    if (m.page == page && m.pages == pages) return;
    m.page = page;
    m.pages = pages;
    changed_ = true;
}

void Progress::setShifted(uint64_t key, const std::set<int>& shifted) {
    auto it = marks_.find(key);
    if (it == marks_.end() || it->second.shifted == shifted) return;
    it->second.shifted = shifted;
    changed_ = true;
}

void Progress::rekey(uint64_t from, uint64_t to) {
    auto it = marks_.find(from);
    if (from == to || it == marks_.end()) return;
    Mark m = it->second;
    marks_.erase(it);
    marks_[to] = m;
    changed_ = true;
}
