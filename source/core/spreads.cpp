#include "spreads.h"

std::vector<Spread> makeSpreads(const std::vector<bool>& wide, const std::set<int>& shifted) {
    std::vector<Spread> out;
    int n = (int)wide.size();
    bool start = true;
    for (int i = 0; i < n;) {
        Spread s;
        if (wide[i]) {
            s.first = i++;
            s.whole = start = true;
            out.push_back(s);
            continue;
        }
        bool alone = start && ((i == 0) != (shifted.count(i) > 0));
        start = false;
        if (alone) {
            s.second = i++;
        } else {
            s.first = i++;
            if (i < n && !wide[i]) s.second = i++;
        }
        out.push_back(s);
    }
    return out;
}

int spreadWith(const std::vector<Spread>& spreads, int page) {
    for (int i = 0; i < (int)spreads.size(); i++)
        if (spreads[i].last() >= page) return i;
    return (int)spreads.size() - 1;
}

int runStart(const std::vector<bool>& wide, int page) {
    while (page > 0 && !wide[page] && !wide[page - 1]) page--;
    return page;
}
