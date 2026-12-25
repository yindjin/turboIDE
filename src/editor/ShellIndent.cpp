#include "editor/ShellIndent.h"

#include "editor/EditorView.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

namespace {

bool IsWordChar(int c) { return std::isalnum(c & 0xFF) || c == '_'; }

void EnsureStyled(EditorView* ed, int upto) {
    if (ed->GetEndStyled() < upto) ed->Colourise(ed->GetEndStyled(), upto);
}

// Satu baris beserta gaya tiap karakternya.
struct Cells {
    Cells(EditorView* ed, int line)
        : raw(ed->GetStyledText(ed->PositionFromLine(line), ed->GetLineEndPosition(line))),
          size(raw.GetDataLen() / 2) {}
    char Char(size_t i) const { return i < size ? static_cast<const char*>(raw.GetData())[2 * i] : '\0'; }
    int Style(size_t i) const { return i < size ? static_cast<const char*>(raw.GetData())[2 * i + 1] & 0xFF : 0; }
    bool Blank(size_t i) const { return Char(i) == ' ' || Char(i) == '\t'; }

    wxMemoryBuffer raw;
    size_t size;
};

// Baris ini dimulai di dalam string atau heredoc? Dilihat dari EOL sebelumnya: karakter pertamanya
// sendiri bisa bergaya lain, mis. $variabel di dalam heredoc.
bool StartsInLiteral(EditorView* ed, int line) {
    return line > 0 && line < ed->GetLineCount() &&
           IsStringStyle(LangId::Shell, ed->GetStyleAt(ed->PositionFromLine(line) - 1));
}

// Perintahnya bersambung ke baris berikutnya: berakhir dengan \ | && atau ||.
bool Continues(EditorView* ed, int line, const Cells& c) {
    if (StartsInLiteral(ed, line + 1)) return false;
    size_t i = c.size;
    while (i > 0 && (c.Blank(i - 1) || c.Style(i - 1) == wxSTC_SH_COMMENTLINE)) --i;
    if (i == 0) return false;
    const char last = c.Char(i - 1);
    if (last == '\\') {
        size_t k = i;
        while (k > 0 && c.Char(k - 1) == '\\') --k;
        return i == c.size && (i - k) % 2 == 1;
    }
    return c.Style(i - 1) == wxSTC_SH_OPERATOR && (last == '|' || (last == '&' && i > 1 && c.Char(i - 2) == '&'));
}

bool IsMeta(int c) { return c > 0 && std::strchr(";|&()<>", c); }

// Baris yang berakhir dengan "abc"\ lalu "def" di kolom 0 adalah satu kata; memberi spasi di depannya
// mengubah arti skrip.
bool GluedToPrevious(EditorView* ed, int line) {
    const int from = ed->PositionFromLine(line - 1), end = ed->GetLineEndPosition(line - 1);
    if (end <= from || ed->GetCharAt(end - 1) != '\\') return false;
    if (end - from < 2) return true;
    const int before = ed->GetCharAt(end - 2);
    if (before == ' ' || before == '\t') return false;
    const bool separated = IsMeta(before) && ed->GetStyleAt(end - 2) == wxSTC_SH_OPERATOR;
    return !separated || IsMeta(ed->GetCharAt(ed->GetLineIndentPosition(line)));
}

enum class Kind { Root, If, Loop, Case, Clause, Brace, Paren };

struct Block {
    Kind kind;
    int outer, inner;     // indent baris penutup, indent isi
    int was;              // indent baris pembukanya sebelum dirapikan
    int line;             // baris pembukanya
    int statement, statementWas;  // perintah tempat blok ini berada; berlanjut sesudah "} ||" atau "done |"
    bool header = false;  // "if …" / "while …" / "case …" yang belum sampai then/do/in
    bool empty = true;    // belum ada baris isi (menentukan gaya pola case)
    bool guess = false;   // "teks)" yang bisa berarti pola case atau penutup "$(" di luar bacaan
};

enum class Sym { If, Then, Else, Elif, Fi, Loop, Do, Done, Case, In, Esac, Open, Close, ParenOpen, ParenClose, EndClause };

struct Token {
    Sym type;
    bool first;  // berada di awal baris
};

// Lexer hanya mengingat 8 tingkat kutip dan "$(". Pada "$(a "$(b "$(c "$(d "$(e)")")")")" kurungnya terbaca
// timpang, padahal baris itu utuh dan tidak membuka apa pun.
bool NestedTooDeep(const Cells& c) {
    int depth = 0, deepest = 0;
    for (size_t i = 0; i < c.size; ++i) {
        if (c.Char(i) == '(') deepest = std::max(deepest, ++depth);
        else if (c.Char(i) == ')') --depth;
    }
    return depth == 0 && deepest > 4;
}

std::vector<Token> Tokenize(const Cells& c, size_t begin) {
    static const struct {
        const char* word;
        Sym type;
    } kWords[] = {{"if", Sym::If},       {"then", Sym::Then},  {"else", Sym::Else},  {"elif", Sym::Elif},
                  {"fi", Sym::Fi},       {"for", Sym::Loop},   {"while", Sym::Loop}, {"until", Sym::Loop},
                  {"select", Sym::Loop}, {"do", Sym::Do},      {"done", Sym::Done},  {"case", Sym::Case},
                  {"in", Sym::In},       {"esac", Sym::Esac}};
    std::vector<Token> v;
    const bool parens = !NestedTooDeep(c);
    for (size_t i = begin; i < c.size;) {
        const bool first = i == begin;
        if (c.Style(i) == wxSTC_SH_WORD) {  // lexer hanya memberi gaya ini di posisi perintah
            std::string word;
            for (; i < c.size && c.Style(i) == wxSTC_SH_WORD; ++i) word += c.Char(i);
            for (const auto& k : kWords)
                if (word == k.word) v.push_back({k.type, first});
            continue;
        }
        if (c.Style(i) == wxSTC_SH_OPERATOR) {
            switch (c.Char(i)) {
                case '{': v.push_back({Sym::Open, first}); break;
                case '}': v.push_back({Sym::Close, first}); break;
                case '(':
                    if (parens) v.push_back({Sym::ParenOpen, first});
                    break;
                case ')':
                    if (parens) v.push_back({Sym::ParenClose, first});
                    break;
                case ';':
                    if (c.Char(i + 1) == ';' || c.Char(i + 1) == '&') {  // ;;  ;&  ;;&
                        v.push_back({Sym::EndClause, first});
                        ++i;
                    }
                    break;
                default: break;
            }
        }
        ++i;
    }
    return v;
}

// Membaca skrip baris demi baris sambil mencatat blok yang masih terbuka.
class Scanner {
public:
    // partial = pembacaan dimulai di tengah skrip, jadi pembuka blok bisa berada di luar bacaan.
    Scanner(EditorView* editor, const Document* d, bool partial) : ed(editor), w(std::max(1, d->indent)), part(partial) {
        open.push_back({Kind::Root, 0, 0, 0, -1, 0, 0});
    }

    // move = geser baris ini ke tempat seharusnya; bila tidak, indent yang ada dianggap benar.
    void Read(int line, bool move) {
        const Cells c(ed, line);
        size_t begin = 0;
        while (begin < c.size && c.Blank(begin)) ++begin;
        const bool literal = StartsInLiteral(ed, line);
        if (begin == c.size) {
            if (!literal) continues = false;
            return;
        }
        const bool comment = !literal && c.Style(begin) == wxSTC_SH_COMMENTLINE;
        const std::vector<Token> tokens = Tokenize(c, begin);
        const int old = ed->GetLineIndentation(line);
        placed = statement;
        placedWas = statementWas;
        if (!literal) {
            const int closes = Leading(tokens);
            int indent = old;
            if (move) indent = closes >= 0 ? open[closes].outer : Place(line, old, comment);
            if (continues && (old == 0) != (indent == 0) && GluedToPrevious(ed, line)) indent = old;
            if (indent != old) ed->SetLineIndentation(line, indent);
            if (comment) return;
            placed = indent;
            placedWas = old;
            if (!continues) {
                if (!move && closes < 0 && !open.back().header) open.back().inner = old;
                open.back().empty = false;
                statement = placed;
                statementWas = placedWas;
            }
        }
        int indent = placed;
        for (const Token& t : tokens) Apply(t, line, &indent);
        continues = Continues(ed, line, c);
    }

    // Blok terdalam dari jenis ini; kurung ( ) membatasi pencarian. -1 = tidak ada.
    int Find(Kind kind) const {
        for (int i = static_cast<int>(open.size()) - 1; i > 0; --i) {
            if (open[i].kind == kind) return i;
            if (open[i].kind == Kind::Paren) break;
        }
        return -1;
    }

    // Sesudah "in" atau ";;" hanya ada pola: "done)" dan "if)" di sini bukan kata kunci.
    bool AtPattern() const { return open.back().kind == Kind::Case && !open.back().header; }

    std::vector<Block> open;
    bool continues = false;    // baris berikutnya masih perintah yang sama
    bool endedClause = false;  // ";;" untuk pola yang berada di luar bacaan
    bool closedOuter = false;  // penutup lain (tidak di awal baris) yang pembukanya di luar bacaan
    int closed = 0;            // indent pembuka dari blok yang terakhir ditutup …
    int closedLine = -1;       // … dan baris penutupnya

private:
    // Kata atau kurung penutup di awal baris: baris itu sejajar dengan pembuka bloknya.
    int Leading(const std::vector<Token>& tokens) const {
        if (tokens.empty() || !tokens[0].first) return -1;
        if (AtPattern() && tokens[0].type != Sym::Esac) return -1;
        switch (tokens[0].type) {
            case Sym::Then:
            case Sym::Else:
            case Sym::Elif:
            case Sym::Fi: return Find(Kind::If);
            case Sym::Do:
            case Sym::Done: return Find(Kind::Loop);
            case Sym::Esac: return Find(Kind::Case);
            case Sym::Close: return Find(Kind::Brace);
            case Sym::ParenClose: return Find(Kind::Paren);
            default: return -1;
        }
    }

    // Indent pola pertama mulai baris ini; komentar dan baris kosong dilewati. -1 = tidak ada.
    int FirstPattern(int line) const {
        for (; line < ed->GetLineCount(); ++line) {
            const int at = ed->GetLineIndentPosition(line);
            if (at >= ed->GetLineEndPosition(line) || ed->GetCharAt(at) == '#') continue;
            return ed->RawText(at, std::min(at + 4, ed->GetLength())) == "esac" ? -1 : ed->GetLineIndentation(line);
        }
        return -1;
    }

    int Place(int line, int old, bool comment) {
        // Sambungan dan syarat if/while yang panjang: jarak ke baris pertamanya dipertahankan (perataan manual).
        if (continues) return statement + (old > statementWas ? old - statementWas : w);
        Block& top = open.back();
        if (top.header) return top.outer + std::max(0, old - top.was);
        // Pola case boleh sejajar dengan "case" atau menjorok: ikuti gaya yang sudah dipakai.
        if (top.kind == Kind::Case && top.empty) {
            const int pattern = comment ? FirstPattern(line + 1) : old;
            if (pattern >= 0 && pattern <= top.was) top.inner = top.outer;
        }
        return top.inner;
    }

    void Push(Kind kind, int line, int indent, bool header = false) {
        open.push_back({kind, indent, indent + w, placedWas, line, statement, statementWas, header});
        statement = placed;  // isi blok bisa mulai di baris yang sama: "{ a &&"
        statementWas = placedWas;
    }
    void Pop(Kind kind, int line, bool first) {
        const int at = Find(kind);
        if (at < 0) {
            if (kind == Kind::Clause) endedClause = true;
            else if (!first) closedOuter = true;
            return;
        }
        closed = open[at].outer;
        closedLine = line;
        statement = open[at].statement;
        statementWas = open[at].statementWas;
        open.erase(open.begin() + at, open.end());
    }
    void Body(Kind kind, int line, int indent, bool header) {  // then, else, elif, do
        const int at = Find(kind);
        if (at < 0) {
            Push(kind, line, indent, header);
            return;
        }
        open.erase(open.begin() + at + 1, open.end());
        open.back().header = header;
    }

    void Apply(const Token& t, int line, int* indent) {
        if (AtPattern() && t.type != Sym::Esac && t.type != Sym::ParenClose) return;
        switch (t.type) {
            case Sym::If: Push(Kind::If, line, *indent, true); break;
            case Sym::Loop: Push(Kind::Loop, line, *indent, true); break;
            case Sym::Case: Push(Kind::Case, line, *indent, true); break;
            case Sym::Open: Push(Kind::Brace, line, *indent); break;
            case Sym::ParenOpen: Push(Kind::Paren, line, *indent); break;
            case Sym::Then:
            case Sym::Else: Body(Kind::If, line, *indent, false); break;
            case Sym::Elif: Body(Kind::If, line, *indent, true); break;
            case Sym::Do: Body(Kind::Loop, line, *indent, false); break;
            case Sym::In:
                if (open.back().kind == Kind::Case) open.back().header = false;
                break;
            case Sym::Fi: Pop(Kind::If, line, t.first); break;
            case Sym::Done: Pop(Kind::Loop, line, t.first); break;
            case Sym::Esac: Pop(Kind::Case, line, t.first); break;
            case Sym::Close: Pop(Kind::Brace, line, t.first); break;
            case Sym::EndClause: Pop(Kind::Clause, line, t.first); break;
            case Sym::ParenClose: {
                size_t at = open.size() - 1;
                while (at > 0 && open[at].kind != Kind::Paren && open[at].kind != Kind::Case) --at;
                if (open[at].kind == Kind::Paren) {
                    Pop(Kind::Paren, line, t.first);
                    break;
                }
                if (at == 0 && (t.first || !part)) break;
                if (at > 0) {
                    open.erase(open.begin() + static_cast<int>(at) + 1, open.end());
                    open.back().header = false;
                }
                Push(Kind::Clause, line, *indent);
                open.back().guess = at == 0;
                *indent = open.back().inner;  // "pola) if x; then": isi if menjorok dari isi polanya
                break;
            }
        }
    }

    EditorView* const ed;
    const int w;
    const bool part;
    int statement = 0, statementWas = 0;  // indent (baru, lama) baris pertama perintah yang sedang dibaca
    int placed = 0, placedWas = 0;        // indent (baru, lama) baris yang sedang dibaca
};

}  // namespace

namespace shellindent {

int AfterNewline(EditorView* ed, Document* d, int prev) {
    EnsureStyled(ed, ed->PositionFromLine(prev + 1));
    const int base = ed->GetLineIndentation(prev), w = std::max(1, d->indent);
    if (StartsInLiteral(ed, prev + 1)) {
        // Baris pertama heredoc mulai dari kolom 0, karena penutupnya ("EOF") tidak boleh menjorok.
        // Hanya "<<-" yang membuang tab di depannya.
        const bool opensHeredoc = !StartsInLiteral(ed, prev) &&
                                  ed->GetStyleAt(ed->PositionFromLine(prev + 1) - 1) == wxSTC_SH_HERE_Q;
        return opensHeredoc && ed->LineRaw(prev).find("<<-") == std::string::npos ? 0 : base;
    }
    // Cukup akibat dari perintah terakhir: mundur ke baris pertamanya.
    int first = prev;
    while (first > 0 && (StartsInLiteral(ed, first) || Continues(ed, first - 1, Cells(ed, first - 1)))) --first;
    const int start = ed->GetLineIndentation(first);
    Scanner scan(ed, d, true);
    for (int l = first; l <= prev; ++l) scan.Read(l, false);
    if (scan.continues) return prev > first && !StartsInLiteral(ed, prev) ? base : start + w;
    const Block& top = scan.open.back();
    if (top.guess || (scan.closedOuter && top.kind == Kind::Root)) {  // perlu tahu pembukanya: baca dari awal
        Scanner all(ed, d, false);
        for (int l = 0; l <= prev; ++l) all.Read(l, false);
        if (all.open.back().line >= first) return all.open.back().inner;
        return all.closedLine >= first ? all.closed : start;
    }
    if (top.kind != Kind::Root) return top.header ? top.outer : top.inner;
    return scan.endedClause ? std::max(0, start - w) : start;
}

void OnChar(EditorView* ed, Document* d, int ch) {
    // "fi" bisa juga awal dari "find". Bila huruf berikutnya membuktikannya, baris kembali ke indent semula.
    static struct {
        const Document* doc;
        int line, indent;
    } moved{nullptr, 0, 0};
    const int line = ed->GetCurrentLine(), pos = ed->GetCurrentPos(), at = ed->GetLineIndentPosition(line);
    if (pos - at < 2 || pos - at > 4) return;
    const std::string word = ed->RawText(at, pos);
    const bool longer = moved.doc == d && moved.line == line && word.size() == 3 && word.compare(0, 2, "fi") == 0;
    moved.doc = nullptr;
    if (longer && IsWordChar(ch)) {
        ed->SetLineIndentation(line, moved.indent);
        ed->GotoPos(ed->GetLineIndentPosition(line) + 3);
        return;
    }
    Kind kind;
    if (word == "fi" || word == "else" || word == "elif") kind = Kind::If;
    else if (word == "done") kind = Kind::Loop;
    else if (word == "esac") kind = Kind::Case;
    else return;
    EnsureStyled(ed, pos);
    if (IsWordChar(ed->GetCharAt(pos)) || StartsInLiteral(ed, line)) return;
    Scanner scan(ed, d, false);
    for (int l = 0; l < line; ++l) scan.Read(l, false);
    const int block = scan.Find(kind), old = ed->GetLineIndentation(line);
    if (block < 0 || scan.open[block].outer >= old || (scan.AtPattern() && kind != Kind::Case)) return;
    ed->SetLineIndentation(line, scan.open[block].outer);
    ed->GotoPos(ed->GetLineIndentPosition(line) + static_cast<int>(word.size()));
    if (word == "fi") moved = {d, line, old};
}

void Reindent(EditorView* ed, Document* d, int from, int to) {
    ed->Colourise(0, to + 1 < ed->GetLineCount() ? ed->PositionFromLine(to + 1) : ed->GetLength());
    Scanner scan(ed, d, false);
    for (int l = 0; l <= to; ++l) scan.Read(l, l >= from);
}

}  // namespace shellindent
