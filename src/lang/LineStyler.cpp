#include "lang/LineStyler.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace {

constexpr size_t npos = std::string::npos;

bool Digit(char c) { return c >= '0' && c <= '9'; }
bool Upper(char c) { return c >= 'A' && c <= 'Z'; }
bool Alpha(char c) { return Upper(c) || (c >= 'a' && c <= 'z'); }
bool Alnum(char c) { return Digit(c) || Alpha(c); }
bool Blank(char c) { return c == ' ' || c == '\t'; }
bool Space(char c) { return Blank(c) || c == '\n' || c == '\r'; }
bool Punct(char c) { return c > ' ' && c < 127 && !Alnum(c); }
bool In(char c, const char* set) { return c && std::strchr(set, c); }

}  // namespace

// --- Markdown -------------------------------------------------------------------

namespace markdown {
namespace {

// Keadaan awal baris, di samping kBlockStart. Panjang pagar ``` disimpan mulai bit ke-8.
enum : int { kAfterBlank = 2, kInList = 4, kIndented = 8, kFence = 16, kTilde = 32, kHtmlComment = 64 };

// Batas supaya satu ketikan tidak pernah memicu pewarnaan ulang yang panjang.
constexpr int kMaxJoin = 200;       // baris per paragraf
constexpr int kMaxFront = 200;      // baris front matter
constexpr size_t kMaxSpan = 2000;   // teks & alamat tautan, tag HTML
constexpr size_t kMaxData = 1 << 20; // gambar yang ditulis sebagai data: URI
constexpr int kMaxDepth = 6;

struct Line {
    size_t begin, text, end, next;  // awal baris, karakter pertama, akhir tanpa EOL, awal baris berikutnya
    int col;                        // kolom karakter pertama
};

class Parser {
public:
    Parser(const char* text, size_t len, size_t begin) : t(text), n(len), base(begin) {}

    Coloured Run(size_t end, int state) {
        size_t p = base;
        if (p == 0) {
            p = FrontMatter();
            state = kAfterBlank;
        }
        while (p < n && (p < end || p == base)) p = Block(p, state);
        Push(state);
        return std::move(out);
    }

private:
    Line LineAt(size_t p) const {
        Line l{p, p, p, p, 0};
        while (l.end < n && t[l.end] != '\n' && t[l.end] != '\r') ++l.end;
        l.next = l.end;
        if (l.next < n && t[l.next] == '\r') ++l.next;
        if (l.next < n && t[l.next] == '\n') ++l.next;
        for (; l.text < l.end && Blank(t[l.text]); ++l.text) l.col += t[l.text] == '\t' ? 4 - l.col % 4 : 1;
        return l;
    }
    char At(size_t i) const { return i < n ? t[i] : ' '; }
    char Before(size_t i) const { return i > 0 ? t[i - 1] : ' '; }
    bool Starts(size_t i, const char* s) const {
        const size_t k = std::strlen(s);
        return n - i >= k && std::memcmp(t + i, s, k) == 0;
    }
    size_t Find(const char* s, size_t i, size_t b) const {
        const size_t k = std::strlen(s);
        for (; i + k <= b; ++i)
            if (std::memcmp(t + i, s, k) == 0) return i;
        return npos;
    }
    size_t RunLen(size_t i, size_t b) const {
        size_t j = i;
        while (j < b && t[j] == t[i]) ++j;
        return j - i;
    }
    bool OnlyBlanks(size_t i, size_t b) const {
        while (i < b && Blank(t[i])) ++i;
        return i == b;
    }

    void Set(size_t a, size_t b, char style) {
        if (out.styles.size() < b - base) out.styles.resize(b - base, Text);
        std::fill(out.styles.begin() + (a - base), out.styles.begin() + (b - base), style);
    }
    void Push(int state, bool start = true) {
        if (!out.states.empty() && out.states.size() < pinned) start = false;
        out.states.push_back(start ? state | kBlockStart : state & ~kBlockStart);
    }

    // --- jenis baris ---
    bool IsRule(const Line& l) const {  // "---", "* * *"
        if (l.text == l.end || l.col > 3 || !In(t[l.text], "-*_")) return false;
        int count = 0;
        for (size_t i = l.text; i < l.end; ++i) {
            if (t[i] == t[l.text]) ++count;
            else if (!Blank(t[i])) return false;
        }
        return count >= 3;
    }
    bool IsUnderline(const Line& l) const {  // "====" atau "----" di bawah judul
        if (l.text == l.end || l.col > 3 || !In(t[l.text], "=-")) return false;
        const size_t r = RunLen(l.text, l.end);
        return r >= 2 && OnlyBlanks(l.text + r, l.end);
    }
    size_t HeadingLen(const Line& l) const {
        if (l.text == l.end || l.col > 3 || t[l.text] != '#') return 0;
        const size_t r = RunLen(l.text, l.end);
        return r <= 6 && (l.text + r == l.end || Blank(t[l.text + r])) ? r : 0;
    }
    size_t FenceLen(size_t i, size_t e) const {
        if (i == e || !In(t[i], "`~")) return 0;
        const size_t r = RunLen(i, e);
        return r < 3 || (t[i] == '`' && std::memchr(t + i + r, '`', e - i - r)) ? 0 : r;
    }
    size_t ItemLen(size_t i, size_t e) const {  // "-", "*", "+", "12.", "3)"
        size_t j = i;
        if (j < e && In(t[j], "-*+")) {
            ++j;
        } else {
            while (j < e && Digit(t[j]) && j - i < 9) ++j;
            if (j == i || j == e || !In(t[j], ".)")) return 0;
            ++j;
        }
        return j == e || Blank(t[j]) ? j - i : 0;
    }
    bool IsFrontMark(const Line& l, const char* mark) const {
        return Starts(l.begin, mark) && OnlyBlanks(l.begin + 3, l.end);
    }
    // Baris yang tidak bisa menjadi sambungan paragraf di atasnya.
    bool Interrupts(const Line& l, bool inList) const {
        const char c = t[l.text];
        if (IsRule(l) || IsUnderline(l) || HeadingLen(l) || FenceLen(l.text, l.end)) return true;
        if (c == '>' || c == '|' || Starts(l.text, "<!--")) return true;
        const size_t m = ItemLen(l.text, l.end);
        return m && (!Digit(c) || inList || (m == 2 && c == '1'));  // "…pada\n2026. Lalu" bukan daftar
    }

    // --- blok ---

    // "---" di baris pertama sampai "---" berikutnya. Tanpa penutup itu garis biasa; penutupnya bisa saja
    // baru akan diketik, jadi baris-baris pertama itu selalu diwarnai ulang dari awal dokumen.
    size_t FrontMatter() {
        const Line first = LineAt(0);
        if (!IsFrontMark(first, "---")) return 0;
        pinned = kMaxFront;
        size_t end = 0, lines = 1;
        for (size_t p = first.next; p < n && lines < pinned && !end; ++lines) {
            const Line l = LineAt(p);
            if (IsFrontMark(l, "---") || IsFrontMark(l, "...")) end = l.next;
            p = l.next;
        }
        if (!end) return 0;
        pinned = lines;
        for (size_t p = 0; p < end;) {
            const Line l = LineAt(p);
            Push(0);
            const bool mark = l.begin == 0 || l.next == end;
            Set(l.begin, l.next, mark ? Rule : l.text < l.end && t[l.text] == '#' ? Comment : Text);
            size_t k = l.text;
            while (k < l.end && (Alnum(t[k]) || In(t[k], "_-."))) ++k;
            if (!mark && k > l.text && k < l.end && t[k] == ':') Set(l.text, k, FrontKey);
            p = l.next;
        }
        return end;
    }

    // Warnai satu blok mulai baris p; hasil = awal blok berikutnya.
    size_t Block(size_t p, int& state) {
        const Line l = LineAt(p);
        Set(l.begin, l.next, Text);
        Push(state);
        if (state & kHtmlComment) {
            const size_t z = Find("-->", l.begin, l.end);
            Set(l.begin, z == npos ? l.next : z + 3, Comment);
            if (z != npos) {
                Inline(z + 3, l.end, Text, 0, 0);
                state &= kInList;
            }
            return l.next;
        }
        if (state & kFence) {
            const bool mark = l.text < l.end && t[l.text] == (state & kTilde ? '~' : '`');
            const size_t r = mark ? RunLen(l.text, l.end) : 0;
            const bool close = r >= static_cast<size_t>(state >> 8) && OnlyBlanks(l.text + r, l.end);
            Set(l.begin, l.next, close ? Fence : CodeBlock);
            if (close) state &= kInList;
            return l.next;
        }
        if (l.text == l.end) {
            if ((state & kIndented) && MoreIndented(l.next)) Set(l.begin, l.next, CodeBlock);
            state |= kAfterBlank;
            return l.next;
        }
        if (l.col >= 4 && !(state & kInList) && (state & (kAfterBlank | kIndented))) {  // kode tanpa pagar
            Set(l.begin, l.next, CodeBlock);
            state = kIndented;
            return l.next;
        }
        const bool leaves = l.col < 2 && ((state & kAfterBlank) || IsRule(l) || HeadingLen(l));
        state = leaves && !(ItemLen(l.text, l.end) && !IsRule(l)) ? 0 : state & kInList;

        if (IsRule(l)) {
            Set(l.begin, l.next, Rule);
            return l.next;
        }
        if (const size_t h = HeadingLen(l)) {
            Set(l.begin, l.next, Heading);
            Inline(l.text + h, l.end, Heading, 0, 0);
            return l.next;
        }
        size_t i = l.text;
        if (t[i] == '>') {
            for (; i < l.end && (t[i] == '>' || Blank(t[i])); ++i)
                if (t[i] == '>') Set(i, i + 1, Marker);
            Inline(i, l.end, Quote, 0, 0);
            return l.next;
        }
        bool item = false;
        while (const size_t m = ItemLen(i, l.end)) {
            Set(i, i + m, Marker);
            i = SkipBlanks(i + m, l.end);
            if (i + 2 < l.end && t[i] == '[' && In(t[i + 1], " xX") && t[i + 2] == ']') {  // "- [x] tugas"
                Set(i, i + 3, Marker);
                i = SkipBlanks(i + 3, l.end);
            }
            state |= kInList;
            item = true;
        }
        if (i == l.end) return l.next;
        if (const size_t f = FenceLen(i, l.end)) {
            Set(item ? i : l.begin, l.next, Fence);
            state |= kFence | (t[i] == '~' ? kTilde : 0) | static_cast<int>(std::min<size_t>(f, 1000)) << 8;
            return l.next;
        }
        if (Starts(i, "<!--") && Find("-->", i, l.end) == npos) {
            Set(i, l.next, Comment);
            state |= kHtmlComment;
            return l.next;
        }
        if (t[i] == '|') {
            Table(i, l.end);
            return l.next;
        }
        Line last = l;
        for (int k = 1; k < kMaxJoin && last.next < n; ++k) {
            const Line r = LineAt(last.next);
            if (r.text == r.end || Interrupts(r, state & kInList)) break;
            Push(state, false);
            last = r;
        }
        Set(l.end, last.next, Text);
        if (!item && !(state & kInList) && last.next < n) {
            const Line r = LineAt(last.next);
            if (IsUnderline(r)) {
                Push(state, false);
                Inline(i, last.end, Heading, 0, 0);
                Set(r.begin, r.next, Rule);
                return r.next;
            }
        }
        Inline(i, last.end, Text, 0, 0);
        return last.next;
    }

    size_t SkipBlanks(size_t i, size_t b) const {
        while (i < b && Blank(t[i])) ++i;
        return i;
    }
    bool MoreIndented(size_t p) const {  // setelah baris-baris kosong ini masih ada kode?
        for (int k = 0; k < kMaxJoin && p < n; ++k) {
            const Line l = LineAt(p);
            if (l.text < l.end) return l.col >= 4;
            p = l.next;
        }
        return false;
    }

    void Table(size_t i, size_t e) {
        bool ruler = true;  // "|---|:--:|"
        for (size_t j = i; j < e; ++j) ruler = ruler && In(t[j], "|:- \t");
        if (ruler) {
            Set(i, e, Rule);
            return;
        }
        Inline(i, e, Text, 0, 0);
        for (size_t j = i; j < e; ++j)
            if (t[j] == '|' && Before(j) != '\\' && out.styles[j - base] != Code) Set(j, j + 1, Rule);
    }

    // --- isi baris ---

    // emph: 1 = miring, 2 = tebal, 3 = keduanya. Judul dan tautan tetap memakai gayanya sendiri.
    static char Plain(char style, int emph) {
        if (style == Heading || style == Link || !emph) return style;
        return emph == 1 ? Emphasis : emph == 2 ? Strong : StrongEmphasis;
    }

    void Inline(size_t a, size_t b, char style, int emph, int depth) {
        if (a >= b) return;
        Set(a, b, Plain(style, emph));
        for (size_t i = a; i < b;) {
            size_t z = 0;
            switch (t[i]) {
                case '\\':
                    z = i + 1 < b && Punct(t[i + 1]) ? i + 2 : 0;
                    break;
                case '`':
                    z = CodeEnd(i, b);
                    if (z) Set(i, z, Code);
                    else z = i + RunLen(i, b);
                    break;
                case '*':
                case '_':
                case '~': {
                    const size_t r = RunLen(i, b), close = depth < kMaxDepth ? EmphasisEnd(i, b, r) : 0;
                    z = i + r;
                    if (!close) break;
                    const int e = emph | static_cast<int>(r);
                    Set(i, close + r, t[i] == '~' ? static_cast<char>(Strike) : Plain(style, e));
                    if (t[i] != '~') Inline(i + r, close, style, e, depth + 1);
                    z = close + r;
                    break;
                }
                case '<': {
                    char s = Text;
                    z = AngleEnd(i, b, &s);
                    if (z) Set(i, z, s);
                    break;
                }
                case '!':
                case '[':
                    z = LinkAt(i, b, emph, depth);
                    break;
                case 'h':
                case 'w':
                    z = UrlEnd(i, b);
                    if (z) Set(i, z, Link);
                    break;
                default:
                    break;
            }
            i = z ? z : i + 1;
        }
    }

    // Posisi sesudah penutup `kode` yang dibuka di i, 0 bila tidak ditutup.
    size_t CodeEnd(size_t i, size_t b) {
        const size_t r = RunLen(i, b);
        if (r > 8) return 0;
        size_t& none = noCode[r - 1];
        for (size_t j = std::max(i + r, none); j < b;) {
            if (t[j] != '`') {
                ++j;
                continue;
            }
            const size_t k = RunLen(j, b);
            j += k;
            if (k == r) return j;
        }
        none = std::max(none, b);
        return 0;
    }

    // Aturan CommonMark: pembuka menempel ke kata di kanannya, penutup ke kata di kirinya,
    // dan "_" di tengah kata (nama_variabel) tidak berarti apa-apa.
    bool Hugs(char next, char prev) const { return !Space(next) && (!Punct(next) || Space(prev) || Punct(prev)); }
    bool CanOpen(size_t i, size_t r) const {
        const char p = Before(i), q = At(i + r);
        return Hugs(q, p) && (t[i] != '_' || !Hugs(p, q) || Punct(p));
    }
    bool CanClose(size_t i, size_t r) const {
        const char p = Before(i), q = At(i + r);
        return Hugs(p, q) && (t[i] != '_' || !Hugs(q, p) || Punct(q));
    }
    // Awal penutup untuk "*", "**", "***", "_", …, "~~" di i; 0 bila itu bukan penekanan.
    size_t EmphasisEnd(size_t i, size_t b, size_t r) {
        const char c = t[i];
        if (r > 3 || (c == '~' && r != 2) || !CanOpen(i, r)) return 0;
        size_t& none = noEmphasis[c == '*' ? 0 : c == '_' ? 1 : 2][r - 1];
        for (size_t j = std::max(i + r, none); j < b;) {
            if (t[j] == '\\') {
                j += 2;
            } else if (t[j] == '`') {
                const size_t z = CodeEnd(j, b);
                j = z ? z : j + RunLen(j, b);
            } else if (t[j] != c) {
                ++j;
            } else {
                const size_t k = RunLen(j, b);
                if ((k == r || (k == 3 && r < 3 && c != '~')) && CanClose(j, k)) return j + k - r;
                j += k;
            }
        }
        none = std::max(none, b);
        return 0;
    }

    // Posisi sesudah pasangan kurung yang dibuka di i, 0 bila tidak ada.
    size_t Matching(size_t i, size_t b) {
        const char open = t[i], close = open == '[' ? ']' : ')';
        b = std::min(b, i + (Starts(i + 1, "data:") ? kMaxData : kMaxSpan));
        int depth = 0;
        for (size_t j = i; j < b;) {
            if (t[j] == '\\') {
                j += 2;
                continue;
            }
            if (t[j] == '`' && open == '[') {
                const size_t z = CodeEnd(j, b);
                j = z ? z : j + RunLen(j, b);
                continue;
            }
            if (t[j] == open) ++depth;
            if (t[j] == close && --depth == 0) return j + 1;
            ++j;
        }
        return 0;
    }

    // [teks](url), ![gambar](url), [teks][ref], [ref]: url, [^catatan]. Kurung siku lain adalah teks biasa.
    size_t LinkAt(size_t i, size_t b, int emph, int depth) {
        const size_t open = t[i] == '!' ? i + 1 : i;
        if (open >= b || t[open] != '[' || depth >= kMaxDepth) return 0;
        const size_t close = Matching(open, b);
        size_t z = 0;
        if (close && t[open + 1] == '^') {
            z = close;
        } else if (close && close < b && In(t[close], "([")) {
            z = Matching(close, b);
        } else if (close && close < b && t[close] == ':' && AtLineStart(i)) {
            for (z = close; z < b && t[z] != '\n' && t[z] != '\r';) ++z;
        }
        if (!z) return open + 1;
        Set(i, close, Link);
        Inline(open + 1, close - 1, Link, emph, depth + 1);
        Set(close, z, Url);
        return z;
    }
    bool AtLineStart(size_t i) const {
        while (i > 0 && Blank(t[i - 1])) --i;
        return i == 0 || t[i - 1] == '\n' || t[i - 1] == '\r';
    }

    // <https://…>, <nama@contoh.id>, <!-- … -->, <tag atribut="…">
    size_t AngleEnd(size_t i, size_t b, char* style) {
        if (Starts(i, "<!--")) {
            const size_t z = Find("-->", std::max(i + 4, noComment), b);
            *style = Comment;
            if (z != npos) return z + 3;
            noComment = std::max(noComment, b);
            return 0;
        }
        size_t j = i + 1;
        if (j < b && t[j] == '/') ++j;
        if (j >= b || !Alpha(t[j])) return 0;
        while (j < b && (Alnum(t[j]) || In(t[j], "-.+"))) ++j;
        b = std::min(b, i + kMaxSpan);
        if (j < b && In(t[j], ":@")) {
            while (j < b && !Space(t[j]) && !In(t[j], "<>")) ++j;
            *style = Link;
            return j < b && t[j] == '>' ? j + 1 : 0;
        }
        if (j < b && !Space(t[j]) && !In(t[j], "/>")) return 0;
        *style = Html;
        for (char quote = 0; j < b; ++j) {
            if (quote) {
                if (t[j] == quote) quote = 0;
            } else if (In(t[j], "\"'")) {
                quote = t[j];
            } else if (t[j] == '>') {
                return j + 1;
            }
        }
        return 0;
    }

    size_t UrlEnd(size_t i, size_t b) const {
        size_t k = 0;
        for (const char* s : {"https://", "http://", "www."})
            if (!k && Starts(i, s)) k = i + std::strlen(s);
        if (!k || Alnum(Before(i))) return 0;
        size_t j = k;
        bool paren = false;
        for (; j < b && !Space(t[j]) && !In(t[j], "<>|`"); ++j) paren = paren || t[j] == '(';
        while (j > k && In(t[j - 1], paren ? ".,:;!?'\"*_~" : ".,:;!?'\"*_~)")) --j;
        return j > k ? j : 0;
    }

    const char* const t;
    const size_t n, base;
    Coloured out;
    size_t pinned = 0;                               // baris front matter (atau calonnya)
    // Sampai posisi ini sudah pasti tidak ada penutupnya.
    size_t noEmphasis[3][3] = {}, noCode[8] = {}, noComment = 0;
};

}  // namespace

Coloured Colour(const char* text, size_t len, size_t begin, size_t end, int state) {
    return Parser(text, len, begin).Run(end, state);
}

}  // namespace markdown

// --- log ------------------------------------------------------------------------

namespace logfile {
namespace {

// Panjang pola di awal s, 0 bila tidak cocok. '0' = satu angka, 'A' = satu huruf, lainnya persis sama.
size_t Match(const char* s, size_t n, const char* pattern) {
    size_t i = 0;
    for (; pattern[i]; ++i) {
        if (i >= n) return 0;
        const char p = pattern[i];
        if (p == '0' ? !Digit(s[i]) : p == 'A' ? !Alpha(s[i]) : s[i] != p) return 0;
    }
    return i;
}

bool Name3(const char* s, size_t n, const char* names) {  // singkatan tiga huruf: "Jan", "Mon"
    if (n < 3) return false;
    for (; *names; names += 3)
        if (std::memcmp(s, names, 3) == 0) return true;
    return false;
}

// Panjang tanggal dan/atau jam di awal s, 0 bila bukan: 2026-12-25T14:03:11.123Z,
// 25/Dec/2026:14:03:11 +0700, Thu Dec 25 14:03:11 2026, 12-25 14:03:11.123, 14:03:11,123.
size_t TimeLen(const char* s, size_t n) {
    size_t i = 0;
    bool weak = false;  // baru berarti tanggal bila diikuti jam
    const auto rest = [&](const char* pattern) { return Match(s + i, n - i, pattern); };
    if (Name3(s, n, "MonTueWedThuFriSatSun")) {
        const size_t k = Match(s, n, "AAA, ") + Match(s, n, "AAA ");
        if (!k) return 0;
        i = k;
        weak = true;
    }
    size_t date = 0;
    for (const char* p : {"0000-00-00", "0000/00/00", "0000.00.00", "00/AAA/0000", "00-AAA-0000", "00 AAA 0000",
                          "00/00/0000", "00-00-0000", "00.00.0000"})
        if (!date) date = rest(p);
    const bool named = !date && Name3(s + i, n - i, "JanFebMarAprMayJunJulAugSepOctNovDec");
    if (named) date = rest("AAA 00") + rest("AAA  0");
    if (!date) date = rest("00-00");
    weak = weak || named || date == 5;
    i += date;
    size_t t = i;
    if (date && t < n && In(s[t], "T :_")) ++t;
    size_t k = 0;
    for (const char* p : {"00:00:00", "0:00:00", "00:00"})
        if (!k) k = Match(s + t, n - t, p);
    if (!k || (t + k < n && (Digit(s[t + k]) || s[t + k] == ':'))) return weak ? 0 : i;
    i = t + k;
    if (i + 1 < n && In(s[i], ".,") && Digit(s[i + 1]))
        for (++i; i < n && Digit(s[i]);) ++i;
    if (i < n && s[i] == 'Z') return i + 1;
    for (const char* p : {"+00:00", "-00:00", " +0000", " -0000", "+0000", "-0000", " +00:00", " -00:00"})
        if (const size_t z = rest(p)) return i + z;
    if (named && rest(" 0000")) i += 5;
    return i;
}

struct Level {
    const char* word;
    Style style;
};
constexpr Level kLevels[] = {
    {"ERROR", Error},   {"ERR", Error},      {"FATAL", Error},  {"CRITICAL", Error}, {"CRIT", Error},
    {"SEVERE", Error},  {"PANIC", Error},    {"ALERT", Error},  {"EMERGENCY", Error}, {"EMERG", Error},
    {"FAILED", Error},  {"FAILURE", Error},  {"FAIL", Error},   {"TRACEBACK", Error}, {"WARNING", Warn},
    {"WARN", Warn},     {"WRN", Warn},       {"INFO", Info},    {"INFORMATION", Info}, {"INF", Info},
    {"NOTICE", Info},   {"DEBUG", Dim},      {"DBG", Dim},      {"TRACE", Dim},      {"VERBOSE", Dim}};

bool EndsWith(const char* s, size_t len, const char* tail) {
    const size_t k = std::strlen(tail);
    return len > k && std::memcmp(s + len - k, tail, k) == 0;
}

// Gaya untuk kata s[i, j). head = belum ada kata lain di baris ini, timed = sudah ada jamnya.
char WordStyle(const char* s, size_t n, size_t i, size_t j, bool head, bool timed) {
    while (j > i && s[j - 1] == '.') --j;
    const size_t len = j - i;
    const char* const w = s + i;
    const char before = i > 0 ? s[i - 1] : ' ', after = j < n ? s[j] : ' ';
    // Android "E/flutter ( 123): …", "12-25 14:03:11.123  123  456 E Tag: …"; klog "E1225 14:03:11 …"
    const bool letter = len == 1 && head && (after == '/' || (timed && before == ' ' && after == ' '));
    if ((letter && In(w[0], "VDIWEF")) || (i == 0 && len == 5 && In(w[0], "IWEF") && Match(w, 5, "A0000")))
        return In(w[0], "EF") ? Error : w[0] == 'W' ? Warn : w[0] == 'I' ? Info : Dim;
    if (EndsWith(w, len, "Exception") || EndsWith(w, len, "Error")) {  // java.lang.NullPointerException, TypeError
        size_t k = len;
        while (k > 0 && !In(w[k - 1], ".$")) --k;
        return Upper(w[k]) ? Error : Text;
    }
    for (const Level& level : kLevels) {
        size_t k = 0;
        int upper = 0;
        while (k < len && level.word[k] == (Upper(w[k]) ? w[k] : w[k] - 32)) upper += Upper(w[k++]);
        if (k < len || level.word[k]) continue;
        // Huruf kecil baru dianggap tingkat log bila letaknya jelas: "[error]", "error:", level=error, "error".
        const bool marked = head || after == ':' || before == '=' || (In(before, "[(<|\"") && In(after, "])>|\""));
        const bool title = upper == 1 && Upper(w[0]) && (level.style == Error || level.style == Warn);
        return marked || title || upper == static_cast<int>(len) ? level.style : Text;
    }
    return Text;
}

void ColourLine(const char* s, size_t n, char* out) {
    std::memset(out, Text, n);
    size_t i = 0;
    while (i < n && Blank(s[i])) ++i;
    if (i > 0 && (Match(s + i, n - i, "at ") || Match(s + i, n - i, "... 0"))) {  // baris stack trace
        std::memset(out, Dim, n);
        return;
    }
    bool head = true, timed = false;
    while (i < n) {
        const char c = s[i], before = i > 0 ? s[i - 1] : ' ';
        size_t j = i + 1;
        char style = Text;
        if (c == '\x1b' && j < n && s[j] == '[') {  // kode warna terminal
            for (++j; j < n && !(s[j] >= '@' && s[j] <= '~');) ++j;
            j = std::min(j + 1, n);
            style = Dim;
        } else if (Alnum(c)) {
            const size_t k = In(before, ".:-_/") ? 0 : TimeLen(s + i, n - i);
            if (k) {
                j = i + k;
                style = Dim;
                timed = true;
            } else {
                while (j < n && (Alnum(s[j]) || In(s[j], "_.$"))) ++j;
                size_t k = j;  // Laravel "production.ERROR:": bagian terakhir dibaca sebagai kata tersendiri
                while (k > i && Upper(s[k - 1])) --k;
                if (k > i && k < j && s[k - 1] == '.') j = k;
                if (Alpha(c)) {
                    style = WordStyle(s, n, i, j, head, timed);
                    head = false;
                }
            }
        } else if (c == '"' || (c == '\'' && !Alnum(before))) {
            size_t k = j;
            while (k < n && (s[k] != c || (c == '\'' && k + 1 < n && Alnum(s[k + 1])))) k += s[k] == '\\' ? 2 : 1;
            if (k < n) {
                size_t e = j;
                while (e < k && Alpha(s[e])) ++e;
                style = e == k && c == '"' ? WordStyle(s, n, j, k, false, false) : static_cast<char>(Text);  // "level":"error"
                if (style == Text) style = String;
                j = k + 1;
                head = false;
            }
        }
        std::memset(out + i, style, j - i);
        i = j;
    }
}

}  // namespace

void Colour(const char* text, size_t len, char* styles) {
    for (size_t i = 0; i < len;) {
        size_t e = i;
        while (e < len && text[e] != '\n' && text[e] != '\r') ++e;
        ColourLine(text + i, e - i, styles + i);
        for (; e < len && (text[e] == '\n' || text[e] == '\r'); ++e) styles[e] = Text;
        i = e;
    }
}

}  // namespace logfile
