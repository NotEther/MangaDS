#include "natsort.h"
#include <cctype>
#include <cstring>

static bool digit(char c) { return c >= '0' && c <= '9'; }
static int lower(char c) { return std::tolower((unsigned char)c); }

bool naturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            while (i < a.size() && a[i] == '0') i++;
            while (j < b.size() && b[j] == '0') j++;
            size_t si = i, sj = j;
            while (i < a.size() && digit(a[i])) i++;
            while (j < b.size() && digit(b[j])) j++;
            size_t la = i - si, lb = j - sj;
            if (la != lb) return la < lb;
            int c = a.compare(si, la, b, sj, lb);
            if (c) return c < 0;
        } else {
            int ca = lower(a[i]), cb = lower(b[j]);
            if (ca != cb) return ca < cb;
            i++; j++;
        }
    }
    size_t ra = a.size() - i, rb = b.size() - j;
    if (ra != rb) return ra < rb;
    return a < b;
}

bool hasExtension(const std::string& name, const char* ext) {
    size_t n = std::strlen(ext);
    if (name.size() < n) return false;
    for (size_t k = 0; k < n; k++)
        if (lower(name[name.size() - n + k]) != lower(ext[k])) return false;
    return true;
}

bool isPageName(const std::string& name) {
    if (name.compare(0, 9, "__MACOSX/") == 0) return false;
    size_t slash = name.find_last_of('/');
    size_t base = slash == std::string::npos ? 0 : slash + 1;
    if (base >= name.size() || name[base] == '.') return false;
    return hasExtension(name, ".jpg") || hasExtension(name, ".jpeg") ||
           hasExtension(name, ".png") || hasExtension(name, ".webp");
}
