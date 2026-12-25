#pragma once
#include "term/VtScreen.h"

#include <string>

// Teks di layar dan riwayat terminal: salin, pilih kata/baris, dan cari tautan.
struct TermPos {
    long long line = 0;
    int col = 0;
    bool operator<(const TermPos& o) const { return line != o.line ? line < o.line : col < o.col; }
    bool operator==(const TermPos& o) const { return line == o.line && col == o.col; }
};
struct TermRange {
    TermPos from, to;  // `to` tidak termasuk
};

std::string TermText(const VtScreen& vt, TermRange r);  // UTF-8; baris yang bersambung tidak dipotong
TermRange TermWordAt(const VtScreen& vt, TermPos at);
TermRange TermLineAt(const VtScreen& vt, TermPos at);  // termasuk sambungannya
std::string TermLinkAt(const VtScreen& vt, TermPos at);  // tautan OSC 8 atau alamat http(s); "" = tidak ada
