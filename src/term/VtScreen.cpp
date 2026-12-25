#include "term/VtScreen.h"

#include "term/CharWidth.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr size_t kMaxHistory = 5000;
constexpr size_t kMaxString = 4u << 20;  // OSC 52 bisa membawa seluruh isi clipboard

// Grafik garis DEC (ESC ( 0) untuk '`' sampai '~'.
constexpr char32_t kDecGraphics[] = U"◆▒␉␌␍␊°±␤␋┘┐┌└┼⎺⎻─⎼⎽├┤┴┬│≤≥π≠£·";

constexpr char32_t kJoiner = 0x200D, kEmojiStyle = 0xFE0F;

bool IsFlagLetter(char32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }
bool IsSkinTone(char32_t c) { return c >= 0x1F3FB && c <= 0x1F3FF; }

void AppendUtf8(std::string* s, char32_t c) {
    if (c < 0x80) {
        s->push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        s->push_back(static_cast<char>(0xC0 | (c >> 6)));
        s->push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        s->push_back(static_cast<char>(0xE0 | (c >> 12)));
        s->push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        s->push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
        s->push_back(static_cast<char>(0xF0 | (c >> 18)));
        s->push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
        s->push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        s->push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

std::string Base64Decode(const std::string& s) {
    std::string out;
    uint32_t acc = 0;
    int bits = 0;
    for (char c : s) {
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26
                    : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) continue;
        acc = acc << 6 | static_cast<uint32_t>(v);
        bits += 6;
        if (bits < 8) continue;
        bits -= 8;
        out.push_back(static_cast<char>(acc >> bits & 0xFF));
    }
    return out;
}

template <typename... Args>
std::string Format(const char* fmt, Args... args) {
    char buf[96];
    std::snprintf(buf, sizeof buf, fmt, args...);
    return buf;
}

}  // namespace

VtScreen::VtScreen(int cols, int rows) : m_cols(std::max(2, cols)), m_rows(std::max(1, rows)) {
    m_screen.assign(m_rows, BlankRow());
    m_other = m_screen;
    Reset();
}

std::u32string VtScreen::Row::Text(int col) const {
    const Cell& c = cells[col];
    if (!c.ch) return {};
    std::u32string s(1, c.ch);
    if (c.extra) s += extra[c.extra - 1];
    return s;
}

const VtScreen::Row& VtScreen::Line(long long line, Row* scratch) const {
    line = std::max(line, FirstLine());
    const long long y = line - ScreenLine();
    if (y >= 0) return m_screen[std::min<long long>(y, m_rows - 1)];
    Unpack(m_history[static_cast<size_t>(line - m_dropped)], m_cols, scratch);
    return *scratch;
}

const std::string& VtScreen::Link(uint16_t id) const {
    static const std::string none;
    return id > 0 && id <= m_links.size() ? m_links[id - 1] : none;
}

std::string VtScreen::Utf8(const std::u32string& s) {
    std::string out;
    for (char32_t c : s) AppendUtf8(&out, c);
    return out;
}

uint32_t VtScreen::Rgb(Color c, uint32_t def) const {
    if (c & kRgb) return c & 0xFFFFFF;
    if (!(c & kPalette)) return def;
    const uint32_t i = c & 0xFF;
    if (i < 16) return palette.ansi[i];
    if (i >= 232) return (8 + (i - 232) * 10) * 0x010101;
    const auto level = [](uint32_t v) { return v ? 55 + v * 40 : 0; };  // kubus warna 6×6×6
    const uint32_t n = i - 16;
    return level(n / 36) << 16 | level(n / 6 % 6) << 8 | level(n % 6);
}

std::string VtScreen::SchemeReport() const { return palette.dark ? "\x1b[?997;1n" : "\x1b[?997;2n"; }

bool VtScreen::TakeDirty(int* top, int* bottom) {
    if (m_dirtyBottom < m_dirtyTop) return false;
    *top = std::max(0, m_dirtyTop);
    *bottom = std::min(m_rows - 1, m_dirtyBottom);
    m_dirtyTop = 0;
    m_dirtyBottom = -1;
    return *top <= *bottom;
}

void VtScreen::Dirty(int top, int bottom) {
    if (m_dirtyBottom < m_dirtyTop) {
        m_dirtyTop = top;
        m_dirtyBottom = bottom;
    } else {
        m_dirtyTop = std::min(m_dirtyTop, top);
        m_dirtyBottom = std::max(m_dirtyBottom, bottom);
    }
}

// --- parser ---------------------------------------------------------------------

void VtScreen::Write(const char* data, size_t n) {
    for (size_t i = 0; i < n; ++i) Decode(static_cast<unsigned char>(data[i]));
}

void VtScreen::Decode(unsigned char b) {
    if (m_cpLeft > 0) {
        if ((b & 0xC0) == 0x80) {
            m_cp = m_cp << 6 | (b & 0x3F);
            if (--m_cpLeft > 0) return;
            const bool bad = m_cp < m_cpMin || m_cp > 0x10FFFF || (m_cp >= 0xD800 && m_cp <= 0xDFFF);
            Input(bad ? 0xFFFD : m_cp);
            return;
        }
        m_cpLeft = 0;  // urutan terpotong
        Input(0xFFFD);
    }
    if (b < 0x80) return Input(b);
    if (b >= 0xC2 && b <= 0xDF) { m_cp = b & 0x1F; m_cpLeft = 1; m_cpMin = 0x80; }
    else if ((b & 0xF0) == 0xE0) { m_cp = b & 0x0F; m_cpLeft = 2; m_cpMin = 0x800; }
    else if (b >= 0xF0 && b <= 0xF4) { m_cp = b & 0x07; m_cpLeft = 3; m_cpMin = 0x10000; }
    else Input(0xFFFD);
}

void VtScreen::Input(char32_t c) {
    // Di dalam string (OSC, DCS, APC, PM, SOS) hanya penutupnya yang berarti.
    if (m_state == State::Str) {
        if (c == 0x07 || c == 0x9C) FinishString();
        else if (c == 0x1B) m_state = State::StrEscape;
        else if (c == 0x18 || c == 0x1A) m_state = State::Ground;
        else if (m_seq.size() < kMaxString && m_strKind == ']') AppendUtf8(&m_seq, c);
        return;
    }
    if (m_state == State::StrEscape) {
        FinishString();
        if (c == '\\') return;
        m_state = State::Escape;  // ESC mengakhiri string dan memulai urutan baru
    }
    if (c == 0x1B) {
        m_state = State::Escape;
        m_seq.clear();
        return;
    }
    if (c == 0x18 || c == 0x1A) {
        m_state = State::Ground;
        return;
    }
    if (c < 0x20) return Control(c);
    if (c == 0x7F || (c >= 0x80 && c < 0xA0)) return;
    switch (m_state) {
        case State::Ground:
            Print(c);
            break;
        case State::Escape:
        case State::EscapeInter:
            Escape(c);
            break;
        case State::Csi:
            if (c >= 0x40 && c <= 0x7E) {
                m_state = State::Ground;
                ParseParams();
                Csi(static_cast<char>(c));
            } else if (c > 0x7E) {
                m_state = State::Ground;
            } else if (m_seq.size() < 512) {
                m_seq.push_back(static_cast<char>(c));
            }
            break;
        default:
            break;
    }
}

void VtScreen::Control(char32_t c) {
    switch (c) {
        case 0x07:
            if (onBell) onBell();
            break;
        case 0x08:
            MoveTo(m_cur.x - 1, m_cur.y);
            break;
        case 0x09: {
            if (m_cur.wrap) break;
            int x = m_cur.x + 1;
            while (x < m_cols - 1 && !m_tabs[x]) ++x;
            MoveTo(x, m_cur.y);
            break;
        }
        case 0x0A:
        case 0x0B:
        case 0x0C:
            LineFeed();
            if (m_newline) m_cur.x = 0;
            m_cur.wrap = false;
            break;
        case 0x0D:
            MoveTo(0, m_cur.y);
            break;
        case 0x0E:
        case 0x0F:
            m_cur.gl = c == 0x0E;
            break;
        default:
            break;
    }
}

void VtScreen::Escape(char32_t c) {
    if (c < 0x30) {  // byte perantara
        m_seq.push_back(static_cast<char>(c));
        m_state = State::EscapeInter;
        return;
    }
    m_state = State::Ground;
    if (!m_seq.empty()) {
        if (m_seq == "(" || m_seq == ")") {
            m_cur.charset[m_seq == ")"] = static_cast<char>(c < 0x80 ? c : 'B');
        } else if (m_seq == "#" && c == '8') {  // DECALN: penuhi layar dengan E
            m_top = 0;
            m_bottom = m_rows - 1;
            for (Row& r : m_screen) {
                r = BlankRow();
                for (Cell& cell : r.cells) cell.ch = 'E';
            }
            MoveTo(0, 0);
            Dirty(0, m_rows - 1);
        }
        return;
    }
    switch (c) {
        case '[':
            m_state = State::Csi;
            break;
        case ']':
        case 'P':
        case 'X':
        case '^':
        case '_':
            m_state = State::Str;
            m_strKind = static_cast<char>(c);
            break;
        case '7': SaveCursor(); break;
        case '8': RestoreCursor(); break;
        case 'D': LineFeed(); m_cur.wrap = false; break;
        case 'E': LineFeed(); MoveTo(0, m_cur.y); break;
        case 'M': ReverseIndex(); break;
        case 'H': m_tabs[m_cur.x] = true; break;
        case 'Z': Reply("\x1b[?62;22c"); break;
        case 'c': Reset(); break;
        default: break;  // termasuk keypad = dan >
    }
}

void VtScreen::ParseParams() {
    m_params.clear();
    m_sub.clear();
    m_inter.clear();
    int v = -1;
    bool sub = false, any = false;
    const auto push = [&] {
        if (m_params.size() < 64) {
            m_params.push_back(v);
            m_sub.push_back(sub);
        }
        v = -1;
    };
    for (char c : m_seq) {
        if (c >= '0' && c <= '9') {
            v = std::min(99999, std::max(v, 0) * 10 + (c - '0'));
            any = true;
        } else if (c == ';' || c == ':') {
            push();
            sub = c == ':';
            any = true;
        } else {
            m_inter.push_back(c);  // awalan ? > = < dan byte perantara
        }
    }
    if (any) push();
}

int VtScreen::Param(size_t i, int def) const { return i < m_params.size() && m_params[i] > 0 ? m_params[i] : def; }

void VtScreen::Csi(char f) {
    if (!m_inter.empty()) return CsiPrivate(f);
    const int n = Param(0, 1), x = m_cur.x, y = m_cur.y;
    // Gerak vertikal berhenti di tepi daerah gulir bila kursor berada di dalamnya.
    const int up = std::max(y - n, y >= m_top ? m_top : 0);
    const int down = std::min(y + n, y <= m_bottom ? m_bottom : m_rows - 1);
    switch (f) {
        case 'A': MoveTo(x, up); break;
        case 'B':
        case 'e': MoveTo(x, down); break;
        case 'C':
        case 'a': MoveTo(x + n, y); break;
        case 'D': MoveTo(x - n, y); break;
        case 'E': MoveTo(0, down); break;
        case 'F': MoveTo(0, up); break;
        case 'G':
        case '`': MoveTo(n - 1, y); break;
        case 'H':
        case 'f': MoveTo(Param(1, 1) - 1, n - 1 + (m_cur.origin ? m_top : 0)); break;
        case 'd': MoveTo(x, n - 1 + (m_cur.origin ? m_top : 0)); break;
        case 'I':
            for (int i = 0; i < std::min(n, m_cols); ++i) Control(0x09);
            break;
        case 'Z': {
            int t = x;
            for (int i = 0; i < n && t > 0; ++i)
                do --t;
                while (t > 0 && !m_tabs[t]);
            MoveTo(t, y);
            break;
        }
        case 'J': EraseDisplay(Param(0, 0)); break;
        case 'K': {
            const int how = Param(0, 0);
            // Kolom terakhir baru saja terisi (kursor "menggantung"): hapus-ke-kanan tidak menghapusnya.
            EraseCells(y, how == 0 ? x + (m_cur.wrap ? 1 : 0) : 0, how == 1 ? x + 1 : m_cols);
            if (how != 1) Cur().wrapped = false;
            break;
        }
        case 'L':
        case 'M':
            if (y < m_top || y > m_bottom) break;
            Scroll(y, m_bottom, f == 'M' ? n : -n, false);
            MoveTo(0, y);
            break;
        case '@': InsertCells(n); break;
        case 'P': DeleteCells(n); break;
        case 'X':
            EraseCells(y, x, std::min(m_cols, x + n));
            m_cur.wrap = false;
            break;
        case 'S': Scroll(m_top, m_bottom, n, false); break;
        case 'T': Scroll(m_top, m_bottom, -n, false); break;
        case 'b':
            if (m_last)
                for (int i = 0; i < std::min(n, m_cols * m_rows); ++i) Print(m_last);
            break;
        case 'c':
            if (Param(0, 0) == 0) Reply("\x1b[?62;22c");  // VT220 dengan warna
            break;
        case 'g':
            if (Param(0, 0) == 0) m_tabs[x] = false;
            else if (Param(0, 0) == 3) m_tabs.assign(m_cols, false);
            break;
        case 'h':
        case 'l':
            for (int p : m_params) {
                if (p == 4) m_insert = f == 'h';
                if (p == 20) m_newline = f == 'h';
            }
            break;
        case 'm': Sgr(); break;
        case 'n':
            if (n == 5) Reply("\x1b[0n");
            if (n == 6) Reply(Format("\x1b[%d;%dR", y - (m_cur.origin ? m_top : 0) + 1, x + 1));
            break;
        case 'r': {
            const int top = n - 1, bottom = std::min(m_rows, Param(1, m_rows)) - 1;
            if (top >= bottom) break;
            m_top = top;
            m_bottom = bottom;
            MoveTo(0, m_cur.origin ? m_top : 0);
            break;
        }
        case 's': SaveCursor(); break;
        case 'u': RestoreCursor(); break;
        case 't':
            if (n == 14) Reply(Format("\x1b[4;%d;%dt", m_rows * cellH, m_cols * cellW));
            if (n == 16) Reply(Format("\x1b[6;%d;%dt", cellH, cellW));
            if (n == 18) Reply(Format("\x1b[8;%d;%dt", m_rows, m_cols));
            break;
        default: break;
    }
}

// CSI dengan awalan atau byte perantara: mode DEC, pertanyaan kemampuan, bentuk kursor.
void VtScreen::CsiPrivate(char f) {
    if (m_inter == "?") {
        if (f == 'h' || f == 'l') {
            const std::vector<int> modes = m_params;
            for (int p : modes) SetMode(p, f == 'h');
        } else if (f == 'J') {
            EraseDisplay(Param(0, 0));
        } else if (f == 'K') {
            m_inter.clear();
            Csi(f);
        } else if (f == 'n') {
            if (Param(0, 0) == 6) Reply(Format("\x1b[?%d;%dR", m_cur.y + 1, m_cur.x + 1));
            if (Param(0, 0) == 996) Reply(SchemeReport());
        }
        // CSI ? u (protokol keyboard kitty) sengaja tidak dijawab = tidak didukung.
    } else if (m_inter == "?$" && f == 'p') {
        Reply(Format("\x1b[?%d;%d$y", Param(0, 0), ModeState(Param(0, 0))));
    } else if (m_inter == "$" && f == 'p') {
        const int p = Param(0, 0);
        Reply(Format("\x1b[%d;%d$y", p, p == 4 ? 2 - m_insert : p == 20 ? 2 - m_newline : 0));
    } else if (m_inter == ">" && f == 'c') {
        Reply("\x1b[>0;276;0c");
    } else if (m_inter == ">" && f == 'q') {
        Reply("\x1bP>|" + program + "\x1b\\");
    } else if (m_inter == " " && f == 'q') {
        const int s = Param(0, 1);
        m_shape = s <= 2 ? CursorShape::Block : s <= 4 ? CursorShape::Underline : CursorShape::Bar;
        Dirty(m_cur.y);
    } else if (m_inter == "!" && f == 'p') {  // DECSTR: reset ringan
        m_cursorVisible = m_autowrap = true;
        m_insert = m_appCursor = false;
        m_top = 0;
        m_bottom = m_rows - 1;
        m_cur.style = {};
        m_cur.origin = false;
        m_cur.charset[0] = m_cur.charset[1] = 'B';
        m_cur.gl = 0;
        m_saved[m_alt] = {};
    }
}

int VtScreen::ModeState(int mode) const {
    const auto s = [](bool on) { return on ? 1 : 2; };
    switch (mode) {
        case 1: return s(m_appCursor);
        case 5: return s(m_reverseVideo);
        case 6: return s(m_cur.origin);
        case 7: return s(m_autowrap);
        case 25: return s(m_cursorVisible);
        case 47:
        case 1047:
        case 1049: return s(m_alt);
        case 1000: return s(m_mouse == Mouse::Click);
        case 1002: return s(m_mouse == Mouse::Drag);
        case 1003: return s(m_mouse == Mouse::Motion);
        case 1004: return s(m_focusEvents);
        case 1006: return s(m_mouseSgr);
        case 1007: return s(m_altScroll);
        case 2004: return s(m_bracketedPaste);
        case 2026: return s(m_sync);
        case 2031: return s(m_schemeEvents);
        default: return 0;  // tidak dikenal
    }
}

void VtScreen::SetMode(int mode, bool on) {
    switch (mode) {
        case 1: m_appCursor = on; break;
        case 5:
            m_reverseVideo = on;
            Dirty(0, m_rows - 1);
            break;
        case 6:
            m_cur.origin = on;
            MoveTo(0, on ? m_top : 0);
            break;
        case 7: m_autowrap = on; break;
        case 25:
            m_cursorVisible = on;
            Dirty(m_cur.y);
            break;
        case 47:
            SwitchScreen(on);
            break;
        case 1047:
            if (!on && m_alt) EraseDisplay(2);
            SwitchScreen(on);
            break;
        case 1048:
            if (on) SaveCursor();
            else RestoreCursor();
            break;
        case 1049:
            if (on) {
                SaveCursor();
                if (m_alt) break;
                SwitchScreen(true);
                EraseDisplay(2);
            } else {
                SwitchScreen(false);
                RestoreCursor();
            }
            break;
        case 1000: m_mouse = on ? Mouse::Click : Mouse::Off; break;
        case 1002: m_mouse = on ? Mouse::Drag : Mouse::Off; break;
        case 1003: m_mouse = on ? Mouse::Motion : Mouse::Off; break;
        case 1004: m_focusEvents = on; break;
        case 1006: m_mouseSgr = on; break;
        case 1007: m_altScroll = on; break;
        case 2004: m_bracketedPaste = on; break;
        case 2026: m_sync = on; break;
        case 2031: m_schemeEvents = on; break;
        default: break;
    }
}

void VtScreen::Sgr() {
    Style& s = m_cur.style;
    if (m_params.empty()) {
        m_params.push_back(0);
        m_sub.push_back(false);
    }
    for (size_t i = 0; i < m_params.size(); ++i) {
        const int p = std::max(0, m_params[i]);
        // Parameter setelah ':' milik parameter ini (mis. 4:3 = garis bawah bergelombang).
        size_t sub = i + 1;
        while (sub < m_params.size() && m_sub[sub]) ++sub;
        const size_t subs = sub - i - 1;
        if (p == 38 || p == 48 || p == 58) {
            Color c = 0;
            const auto at = [&](size_t k) { return static_cast<uint32_t>(k < m_params.size() ? std::max(0, std::min(255, m_params[k])) : 0); };
            const int kind = i + 1 < m_params.size() ? m_params[i + 1] : -1;
            if (kind == 5) {
                c = kPalette | at(i + 2);
                if (!subs) sub = i + 3;
            } else if (kind == 2) {
                const size_t k = i + 2 + (subs > 4 ? 1 : 0);  // 38:2:<ruang warna>:r:g:b
                c = kRgb | at(k) << 16 | at(k + 1) << 8 | at(k + 2);
                if (!subs) sub = i + 5;
            } else if (!subs) {
                sub = i + 2;
            }
            if (p == 38 && c) s.fg = c;
            if (p == 48 && c) s.bg = c;
            i = sub - 1;
            continue;
        }
        const auto set = [&s](uint16_t f) { s.flags |= f; };
        const auto clear = [&s](int f) { s.flags &= static_cast<uint16_t>(~f); };
        switch (p) {
            case 0: s.fg = s.bg = 0; s.flags = 0; break;
            case 1: set(kBold); break;
            case 2: set(kDim); break;
            case 3: set(kItalic); break;
            case 4: subs && m_params[i + 1] == 0 ? clear(kUnderline) : set(kUnderline); break;
            case 7: set(kInverse); break;
            case 8: set(kHidden); break;
            case 9: set(kStrike); break;
            case 21: set(kUnderline); break;
            case 22: clear(kBold | kDim); break;
            case 23: clear(kItalic); break;
            case 24: clear(kUnderline); break;
            case 27: clear(kInverse); break;
            case 28: clear(kHidden); break;
            case 29: clear(kStrike); break;
            case 39: s.fg = 0; break;
            case 49: s.bg = 0; break;
            default:
                if (p >= 30 && p <= 37) s.fg = kPalette | static_cast<uint32_t>(p - 30);
                else if (p >= 40 && p <= 47) s.bg = kPalette | static_cast<uint32_t>(p - 40);
                else if (p >= 90 && p <= 97) s.fg = kPalette | static_cast<uint32_t>(p - 90 + 8);
                else if (p >= 100 && p <= 107) s.bg = kPalette | static_cast<uint32_t>(p - 100 + 8);
                break;
        }
        i = sub - 1;
    }
}

void VtScreen::FinishString() {
    m_state = State::Ground;
    std::string s;
    s.swap(m_seq);
    if (m_strKind == ']') Osc(s);
}

void VtScreen::Osc(const std::string& s) {
    const size_t semi = s.find(';');
    if (semi == std::string::npos) return;
    const int code = std::atoi(s.substr(0, semi).c_str());
    const std::string arg = s.substr(semi + 1);
    const auto color = [](uint32_t c) {
        return Format("rgb:%02x%02x/%02x%02x/%02x%02x", c >> 16, c >> 16, c >> 8 & 0xFF, c >> 8 & 0xFF, c & 0xFF, c & 0xFF);
    };
    switch (code) {
        case 0:
        case 2:
            if (onTitle) onTitle(arg);
            break;
        case 4: {  // 4;<indeks>;?
            const size_t q = arg.find(";?");
            const int i = std::atoi(arg.c_str());
            if (q != std::string::npos && i >= 0 && i < 256)
                Reply(Format("\x1b]4;%d;", i) + color(Rgb(kPalette | static_cast<uint32_t>(i), 0)) + "\x1b\\");
            break;
        }
        case 8: {  // 8;<parameter>;<url>
            const size_t p = arg.find(';');
            m_cur.style.link = p == std::string::npos || p + 1 >= arg.size() ? 0 : AddLink(arg.substr(p + 1));
            break;
        }
        case 10:
        case 11:
        case 12:
            if (arg == "?")
                Reply(Format("\x1b]%d;", code) + color(code == 11 ? palette.bg : palette.fg) + "\x1b\\");
            break;
        case 52: {  // 52;<tujuan>;<base64>. Membaca clipboard ("?") tidak diizinkan.
            const size_t p = arg.find(';');
            if (p != std::string::npos && arg.compare(p + 1, std::string::npos, "?") != 0 && onClipboard)
                onClipboard(Base64Decode(arg.substr(p + 1)));
            break;
        }
        default: break;
    }
}

uint16_t VtScreen::AddLink(const std::string& url) {
    const auto it = std::find(m_links.rbegin(), m_links.rend(), url);
    if (it != m_links.rend()) return static_cast<uint16_t>(m_links.rend() - it);
    if (m_links.size() >= 2000) {  // sesi sangat panjang: lepas semua tautan lama
        m_links.clear();
        for (auto* screen : {&m_screen, &m_other})
            for (Row& r : *screen)
                for (Cell& c : r.cells) c.style.link = 0;
        for (PackedLine& p : m_history)
            for (Run& r : p.runs) r.style.link = 0;
        m_saved[0].style.link = m_saved[1].style.link = 0;
    }
    m_links.push_back(url);
    return static_cast<uint16_t>(m_links.size());
}

// --- isi layar ------------------------------------------------------------------

VtScreen::Cell VtScreen::BlankCell() const {
    Cell c;
    c.style.bg = m_cur.style.bg;  // area yang dihapus memakai warna latar saat ini
    return c;
}

VtScreen::Row VtScreen::BlankRow() const {
    Row r;
    r.cells.assign(m_cols, BlankCell());
    return r;
}

void VtScreen::Trim(Row& r, int cols) {
    r.cells.resize(cols);
    if (r.cells.back().style.flags & kWide) r.cells.back() = Cell();  // separuh kanannya ikut terpotong
}

// Baris yang akan ditulisi: sisa kolom di luar tepi kanan (lihat Resize) tidak berlaku lagi.
VtScreen::Row& VtScreen::Edit(int y) {
    Row& r = m_screen[y];
    if (static_cast<int>(r.cells.size()) != m_cols) Trim(r, m_cols);
    return r;
}

// Karakter lebar yang terpotong di batas kolom x dikosongkan (kedua separuhnya).
void VtScreen::Split(Row& r, int x) {
    if (x <= 0 || x >= m_cols || !(r.cells[x].style.flags & kTail)) return;
    for (Cell* c : {&r.cells[x - 1], &r.cells[x]}) {
        c->ch = 0;
        c->extra = 0;
        c->style.flags &= static_cast<uint16_t>(~(kWide | kTail));
    }
}

void VtScreen::Print(char32_t c) {
    if (c >= 0x60 && c <= 0x7E && m_cur.charset[m_cur.gl] == '0') c = kDecGraphics[c - 0x60];
    const int w = CharWidth(c);
    if (c >= 0x300 && Join(c, w)) return;
    if (w == 0) return;
    m_last = c;
    if (m_autowrap && (m_cur.wrap || m_cur.x + w > m_cols)) {
        if (!m_cur.wrap) EraseCells(m_cur.y, m_cur.x, m_cols);  // karakter lebar tidak muat: kolom sisanya kosong
        Cur().wrapped = true;
        m_cur.x = 0;
        LineFeed();
    }
    m_cur.wrap = false;
    const int x = std::min(m_cur.x, m_cols - w);
    if (m_insert) InsertCells(w);
    Row& r = Edit(m_cur.y);
    if (r.extra.size() > static_cast<size_t>(m_cols)) {  // buang sambungan yang sudah tertimpa
        std::vector<std::u32string> used;
        for (Cell& cell : r.cells)
            if (cell.extra) {
                used.push_back(std::move(r.extra[cell.extra - 1]));
                cell.extra = static_cast<uint16_t>(used.size());
            }
        r.extra.swap(used);
    }
    Split(r, x);
    Split(r, x + w);
    Cell& cell = r.cells[x];
    cell.ch = c;
    cell.extra = 0;
    cell.style = m_cur.style;
    if (w == 2) {
        cell.style.flags |= kWide;
        Cell& tail = r.cells[x + 1];
        tail = Cell();
        tail.style = m_cur.style;
        tail.style.flags |= kTail;
    }
    Dirty(m_cur.y);
    m_cur.x = x + w;
    if (m_cur.x >= m_cols) {
        m_cur.x = m_cols - 1;
        m_cur.wrap = true;
    }
}

// Aksen, penyambung emoji, warna kulit, dan pasangan huruf bendera menempel ke karakter di kiri kursor.
bool VtScreen::Join(char32_t c, int width) {
    int x = m_cur.x - (m_cur.wrap ? 0 : 1);
    Row& r = Edit(m_cur.y);
    if (x > 0 && (r.cells[x].style.flags & kTail)) --x;
    if (x < 0 || !r.cells[x].ch) return false;
    Cell& cell = r.cells[x];
    const bool wide = cell.style.flags & kWide;
    const char32_t before = cell.extra ? r.extra[cell.extra - 1].back() : cell.ch;
    if (width > 0 && !(before == kJoiner && width == 2) && !(wide && IsSkinTone(c)) &&
        !(IsFlagLetter(c) && !cell.extra && IsFlagLetter(cell.ch)))
        return false;
    if (!cell.extra) {
        if (r.extra.size() >= 60000) return true;
        r.extra.emplace_back();
        cell.extra = static_cast<uint16_t>(r.extra.size());
    }
    std::u32string& s = r.extra[cell.extra - 1];
    if (s.size() < 16) s.push_back(c);
    if (c == kEmojiStyle && !wide && !m_cur.wrap) {  // ⚠ + FE0F: tampil sebagai emoji dua kolom
        Split(r, x + 2);
        cell.style.flags |= kWide;
        Cell& tail = r.cells[x + 1];
        tail = Cell();
        tail.style = cell.style;
        tail.style.flags = static_cast<uint16_t>((cell.style.flags & ~kWide) | kTail);
        m_cur.x = x + 2;
        if (m_cur.x >= m_cols) {
            m_cur.x = m_cols - 1;
            m_cur.wrap = true;
        }
    }
    Dirty(m_cur.y);
    return true;
}

void VtScreen::MoveTo(int x, int y) {
    Dirty(m_cur.y);
    m_cur.wrap = false;
    m_cur.x = std::max(0, std::min(x, m_cols - 1));
    m_cur.y = m_cur.origin ? std::max(m_top, std::min(y, m_bottom)) : std::max(0, std::min(y, m_rows - 1));
    Dirty(m_cur.y);
}

void VtScreen::LineFeed() {
    Dirty(m_cur.y);
    if (m_cur.y == m_bottom) Scroll(m_top, m_bottom, 1, true);
    else if (m_cur.y < m_rows - 1) ++m_cur.y;
    Dirty(m_cur.y);
}

void VtScreen::ReverseIndex() {
    if (m_cur.y == m_top) Scroll(m_top, m_bottom, -1, false);
    else MoveTo(m_cur.x, m_cur.y - 1);
}

void VtScreen::Scroll(int top, int bottom, int lines, bool keep) {
    const int height = bottom - top + 1, n = std::min(std::abs(lines), height);
    const auto first = m_screen.begin() + top, last = m_screen.begin() + bottom + 1;
    if (lines > 0) {
        if (keep && top == 0 && !m_alt)
            for (int i = 0; i < n; ++i) PushHistory(m_screen[i]);
        std::rotate(first, first + n, last);
        for (int i = 0; i < n; ++i) m_screen[bottom - i] = BlankRow();
    } else {
        std::rotate(first, last - n, last);
        for (int i = 0; i < n; ++i) m_screen[top + i] = BlankRow();
    }
    Dirty(top, bottom);
}

void VtScreen::EraseCells(int y, int from, int to) {
    if (from >= to) return;
    Row& r = Edit(y);
    Split(r, from);
    Split(r, to);
    std::fill(r.cells.begin() + from, r.cells.begin() + to, BlankCell());
    if (from == 0 && to == m_cols) r.extra.clear();
    Dirty(y);
}

void VtScreen::EraseDisplay(int how) {
    if (how == 3) {  // hapus riwayat gulir
        if (m_alt) return;
        m_dropped += static_cast<long long>(m_history.size());
        m_history.clear();
        Dirty(0, m_rows - 1);
        return;
    }
    if (how > 3) return;
    const int y = m_cur.y;
    if (how == 0) EraseCells(y, m_cur.x + (m_cur.wrap ? 1 : 0), m_cols);
    if (how == 1) EraseCells(y, 0, m_cur.x + 1);
    const int from = how == 0 ? y + 1 : 0, to = how == 1 ? y : m_rows;
    for (int i = from; i < to; ++i) m_screen[i] = BlankRow();
    if (how == 0) Cur().wrapped = false;
    Dirty(std::min(from, y), std::max(to - 1, y));
}

void VtScreen::InsertCells(int n) {
    Row& r = Edit(m_cur.y);
    const int x = m_cur.x;
    n = std::min(n, m_cols - x);
    Split(r, x);
    r.cells.insert(r.cells.begin() + x, n, BlankCell());
    Trim(r, m_cols);
    m_cur.wrap = false;
    Dirty(m_cur.y);
}

void VtScreen::DeleteCells(int n) {
    Row& r = Edit(m_cur.y);
    const int x = m_cur.x;
    n = std::min(n, m_cols - x);
    Split(r, x);
    Split(r, x + n);
    r.cells.erase(r.cells.begin() + x, r.cells.begin() + x + n);
    r.cells.resize(m_cols, BlankCell());
    m_cur.wrap = false;
    Dirty(m_cur.y);
}

void VtScreen::SwitchScreen(bool alt) {
    if (alt == m_alt) return;
    m_alt = alt;
    m_screen.swap(m_other);
    // Daerah gulir milik masing-masing layar: program yang mati di layar alternatif tidak merusak layar utama.
    std::swap(m_top, m_otherTop);
    std::swap(m_bottom, m_otherBottom);
    if (alt) {
        m_top = 0;
        m_bottom = m_rows - 1;
    }
    Dirty(0, m_rows - 1);
}

void VtScreen::RestoreCursor() {
    Dirty(m_cur.y);
    m_cur = m_saved[m_alt];
    m_cur.x = std::min(m_cur.x, m_cols - 1);
    m_cur.y = std::min(m_cur.y, m_rows - 1);
    Dirty(m_cur.y);
}

void VtScreen::ResetTabs() {
    m_tabs.assign(m_cols, false);
    for (int x = 8; x < m_cols; x += 8) m_tabs[x] = true;
}

void VtScreen::Reset() {
    m_alt = false;
    m_cur = m_saved[0] = m_saved[1] = Cursor();
    m_dropped += static_cast<long long>(m_history.size());
    m_history.clear();
    m_screen.assign(m_rows, BlankRow());
    m_other = m_screen;
    m_links.clear();
    m_top = m_otherTop = 0;
    m_bottom = m_otherBottom = m_rows - 1;
    m_last = 0;
    m_autowrap = m_cursorVisible = m_altScroll = true;
    m_insert = m_newline = m_appCursor = m_bracketedPaste = m_focusEvents = m_schemeEvents = false;
    m_reverseVideo = m_mouseSgr = m_sync = false;
    m_mouse = Mouse::Off;
    m_shape = CursorShape::Block;
    ResetTabs();
    Dirty(0, m_rows - 1);
}

void VtScreen::Resize(int cols, int rows) {
    cols = std::max(2, cols);
    rows = std::max(1, rows);
    if (cols == m_cols && rows == m_rows) return;
    const bool alt = m_alt;
    const auto fit = [&](std::vector<Row>& screen, Cursor& cur, bool main) {
        // Lebih pendek: buang baris di bawah kursor dulu, sisanya naik ke riwayat.
        while (static_cast<int>(screen.size()) > rows) {
            if (static_cast<int>(screen.size()) - 1 > cur.y) {
                screen.pop_back();
                continue;
            }
            if (main) PushHistory(screen.front());
            screen.erase(screen.begin());
            --cur.y;
        }
        // Lebih tinggi: riwayat turun lagi bila kursor di baris terbawah, selain itu tambah baris kosong.
        while (static_cast<int>(screen.size()) < rows) {
            if (main && !conpty && !m_history.empty() && cur.y == static_cast<int>(screen.size()) - 1) {
                Row r;
                Unpack(m_history.back(), std::max(cols, m_cols), &r);
                m_history.pop_back();
                screen.insert(screen.begin(), std::move(r));
                ++cur.y;
            } else {
                screen.emplace_back();
            }
        }
        // Layar utama: kolom yang tidak muat lagi disimpan, dan tampil kembali bila jendela dilebarkan.
        for (Row& r : screen)
            if (main) r.cells.resize(std::max<size_t>(cols, r.cells.size()));
            else Trim(r, cols);
        if (cur.wrap && cols > m_cols) {  // sekarang ada tempat tepat setelah karakter terakhir
            ++cur.x;
            cur.wrap = false;
        }
        cur.y = std::max(0, cur.y);
        cur.x = std::min(cur.x, cols - 1);
    };
    // Layar utama selalu diurus lebih dulu: hanya dia yang punya riwayat.
    fit(alt ? m_other : m_screen, alt ? m_saved[0] : m_cur, true);
    fit(alt ? m_screen : m_other, alt ? m_cur : m_saved[1], false);
    m_cols = cols;
    m_rows = rows;
    m_top = m_otherTop = 0;
    m_bottom = m_otherBottom = rows - 1;
    ResetTabs();
    Dirty(0, m_rows - 1);
}

// --- riwayat gulir --------------------------------------------------------------

void VtScreen::PushHistory(const Row& r) {
    m_history.push_back(Pack(r));
    if (m_history.size() <= kMaxHistory) return;
    m_history.pop_front();
    ++m_dropped;
}

VtScreen::PackedLine VtScreen::Pack(const Row& r) {
    PackedLine p;
    p.wrapped = r.wrapped;
    int end = static_cast<int>(r.cells.size());
    while (end > 0 && !r.cells[end - 1].ch && r.cells[end - 1].style == Style()) --end;
    for (int x = 0; x < end; ++x) {
        const Cell& c = r.cells[x];
        if (c.style.flags & kTail) continue;  // tersirat dari kWide di kirinya
        AppendUtf8(&p.text, c.ch ? c.ch : U' ');
        if (c.extra)
            for (char32_t e : r.extra[c.extra - 1]) {
                p.text.push_back('\x01');  // sambungan dari karakter sebelumnya
                AppendUtf8(&p.text, e);
            }
        if (p.runs.empty() || !(p.runs.back().style == c.style)) p.runs.push_back({0, c.style});
        ++p.runs.back().count;
    }
    p.text.shrink_to_fit();
    p.runs.shrink_to_fit();
    return p;
}

void VtScreen::Unpack(const PackedLine& p, int cols, Row* out) {
    out->cells.assign(cols, Cell());
    out->extra.clear();
    out->wrapped = p.wrapped;
    const char* s = p.text.data();
    const char* end = s + p.text.size();
    const auto next = [&]() -> char32_t {
        const unsigned char b = static_cast<unsigned char>(*s++);
        int more = b < 0x80 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3;
        char32_t c = more ? b & (0x3F >> more) : b;
        while (more-- > 0 && s < end) c = c << 6 | (static_cast<unsigned char>(*s++) & 0x3F);
        return c;
    };
    int x = 0;
    for (const Run& run : p.runs)
        for (int i = 0; i < run.count && s < end; ++i) {
            const char32_t ch = next();
            std::u32string extra;
            while (s < end && *s == '\x01') {
                ++s;
                extra.push_back(next());
            }
            const int w = run.style.flags & kWide ? 2 : 1;
            if (x + w > cols) return;  // jendela sekarang lebih sempit
            Cell& c = out->cells[x];
            c.ch = ch;
            c.style = run.style;
            if (!extra.empty()) {
                out->extra.push_back(std::move(extra));
                c.extra = static_cast<uint16_t>(out->extra.size());
            }
            if (w == 2) {
                Cell& tail = out->cells[x + 1];
                tail.style = run.style;
                tail.style.flags = static_cast<uint16_t>((run.style.flags & ~kWide) | kTail);
            }
            x += w;
        }
}
