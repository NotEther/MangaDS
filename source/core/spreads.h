#pragma once
// Decides which pages lie side by side in book view.
#include <set>
#include <vector>

struct Spread {
    int first = -1, second = -1;  // in reading order; -1 is an empty side
    bool whole = false;           // one double-page picture across both sides (in first)
    int page() const { return first >= 0 ? first : second; }
    int last() const { return second >= 0 ? second : first; }
};

// A run of normal pages starts at page 0 and after every double-page picture. The cover stands
// alone, so later pages pair up; other runs start with a pair. `shifted` holds the first page
// of each run where that is reversed.
std::vector<Spread> makeSpreads(const std::vector<bool>& wide, const std::set<int>& shifted);
int spreadWith(const std::vector<Spread>& spreads, int page);
int runStart(const std::vector<bool>& wide, int page);
