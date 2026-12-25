#include "term/TermText.h"

#include <algorithm>
#include <vector>

namespace {

long long LastLine(const VtScreen& vt) { return vt.ScreenLine() + vt.Rows() - 1; }

// Baris logis: gabungan baris layar yang bersambung. Satu entri per karakter.
struct Logical {
    std::u32string text;
    std::vector<TermPos> at;
    size_t index = 0;  // karakter di posisi yang ditanyakan
};

Logical LogicalLine(const VtScreen& vt, TermPos p) {
    Logical l;
    VtScreen::Row scratch;
    long long first = p.line;
    while (first > vt.FirstLine() && p.line - first < 200 && vt.Line(first - 1, &scratch).wrapped) --first;
    for (long long y = first; y <= LastLine(vt) && y - first < 400; ++y) {
        const VtScreen::Row& r = vt.Line(y, &scratch);
        for (int x = 0; x < vt.Cols(); ++x) {
            // Kolom terakhir yang kosong di baris bersambung: karakter lebar berikutnya tidak muat di sana.
            const bool spacer = r.wrapped && !r.cells[x].ch && x == vt.Cols() - 1 && !l.text.empty();
            if (!(r.cells[x].style.flags & VtScreen::kTail) && !spacer) {
                l.text.push_back(r.cells[x].ch ? r.cells[x].ch : U' ');
                l.at.push_back({y, x});
            }
            if (y == p.line && x == p.col) l.index = l.text.size() - 1;
        }
        if (!r.wrapped) break;
    }
    return l;
}

TermPos After(const VtScreen& vt, TermPos p) {
    VtScreen::Row scratch;
    return {p.line, p.col + (vt.Line(p.line, &scratch).cells[p.col].style.flags & VtScreen::kWide ? 2 : 1)};
}

TermPos Clamp(const VtScreen& vt, TermPos p) {
    p.line = std::max(vt.FirstLine(), std::min(p.line, LastLine(vt)));
    p.col = std::max(0, std::min(p.col, vt.Cols() - 1));
    return p;
}

}  // namespace

std::string TermText(const VtScreen& vt, TermRange r) {
    std::string out;
    VtScreen::Row scratch;
    if (r.from.line < vt.FirstLine()) r.from = {vt.FirstLine(), 0};
    for (long long y = r.from.line; y <= std::min(r.to.line, LastLine(vt)); ++y) {
        const VtScreen::Row& row = vt.Line(y, &scratch);
        const int begin = y == r.from.line ? r.from.col : 0, end = y == r.to.line ? std::min(r.to.col, vt.Cols()) : vt.Cols();
        std::string line;
        size_t used = 0;  // tanpa kolom kosong di ujung kanan
        for (int x = begin; x < end; ++x) {
            if (row.cells[x].style.flags & VtScreen::kTail) continue;
            const std::u32string s = row.Text(x);
            line += s.empty() ? " " : VtScreen::Utf8(s);
            if (!s.empty()) used = line.size();
        }
        out.append(line, 0, used);
        if (!row.wrapped && y < r.to.line) out += "\n";
    }
    return out;
}

TermRange TermWordAt(const VtScreen& vt, TermPos at) {
    at = Clamp(vt, at);
    const Logical l = LogicalLine(vt, at);
    const auto word = [&](size_t i) { return std::u32string(U" \t\"'`()[]{}<>|,;│").find(l.text[i]) == std::u32string::npos; };
    size_t a = l.index, b = l.index;
    if (word(a)) {
        while (a > 0 && word(a - 1)) --a;
        while (b + 1 < l.text.size() && word(b + 1)) ++b;
    }
    return {l.at[a], After(vt, l.at[b])};
}

TermRange TermLineAt(const VtScreen& vt, TermPos at) {
    const Logical l = LogicalLine(vt, Clamp(vt, at));
    return {l.at.front(), {l.at.back().line, vt.Cols()}};
}

std::string TermLinkAt(const VtScreen& vt, TermPos at) {
    if (at.line < vt.FirstLine() || at.line > LastLine(vt) || at.col < 0 || at.col >= vt.Cols()) return {};
    VtScreen::Row scratch;
    if (const uint16_t id = vt.Line(at.line, &scratch).cells[at.col].style.link) return vt.Link(id);
    const Logical l = LogicalLine(vt, at);
    for (const std::u32string scheme : {U"https://", U"http://"}) {
        const size_t from = l.text.rfind(scheme, l.index);
        if (from == std::u32string::npos) continue;
        size_t to = l.text.find_first_of(U" \t\"'`<>|│", from);
        if (to == std::u32string::npos) to = l.text.size();
        while (to > from && std::u32string(U".,;:!?)]}").find(l.text[to - 1]) != std::u32string::npos) --to;
        if (l.index < to) return VtScreen::Utf8(l.text.substr(from, to - from));
    }
    return {};
}
