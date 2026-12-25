#include "editor/Indent.h"

#include "editor/EditorView.h"
#include "editor/ShellIndent.h"
#include "lang/Languages.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool IsWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

bool StartsWithWord(const std::string& t, const char* w) {
    size_t n = std::strlen(w);
    return t.compare(0, n, w) == 0 && (t.size() == n || !IsWordChar(t[n]));
}

bool EndsWithWord(const std::string& t, const char* w) {
    size_t n = std::strlen(w);
    if (t.size() < n || t.compare(t.size() - n, n, w) != 0) return false;
    return t.size() == n || !IsWordChar(t[t.size() - n - 1]);
}

bool EndsWith(const std::string& t, const char* w) {
    size_t n = std::strlen(w);
    return t.size() >= n && t.compare(t.size() - n, n, w) == 0;
}

void EnsureStyled(EditorView* ed, int upto) {
    int end = ed->GetEndStyled();
    if (end < upto) ed->Colourise(end, upto);
}

bool IsOpAt(EditorView* ed, LangId lang, int pos) {
    if (GetLang(lang).operatorStyles.empty()) return true;
    return IsOperatorStyle(lang, ed->GetStyleAt(pos));
}

// Posisi karakter bermakna terakhir di baris (lewati spasi & komentar di ujung).
int LastCodePos(EditorView* ed, LangId lang, int line) {
    int a = ed->PositionFromLine(line), b = ed->GetLineEndPosition(line);
    for (int p = b - 1; p >= a; --p) {
        int c = ed->GetCharAt(p) & 0xFF;
        if (c == ' ' || c == '\t') continue;
        if (IsCommentStyle(lang, ed->GetStyleAt(p))) continue;
        return p;
    }
    return -1;
}

bool IsVoidTag(const std::string& name) {
    static const char* kVoid[] = {"area", "base", "br", "col", "embed", "hr", "img", "input",
                                  "link", "meta", "param", "source", "track", "wbr"};
    for (const char* v : kVoid)
        if (name == v) return true;
    return !name.empty() && name[0] == '!';
}

struct LineScan {
    bool blank = true;
    bool startsInComment = false;
    bool startsInString = false;
    char first = 0;
    int net = 0;             // perubahan kedalaman setelah baris ini
    int leadingClosers = 0;  // penutup di awal baris (baris itu sendiri mundur)
    std::string trimmed;
};

LineScan ScanLine(EditorView* ed, Document* d, int line, IndentFamily fam) {
    LineScan s;
    const LangId lang = d->lang;
    const int a = ed->PositionFromLine(line);
    const std::string text = ed->RawText(a, ed->GetLineEndPosition(line));
    s.trimmed = Trim(text);
    if (s.trimmed.empty()) return s;
    s.blank = false;
    s.first = s.trimmed[0];
    int st0 = ed->GetStyleAt(ed->GetLineIndentPosition(line));
    s.startsInComment = IsCommentStyle(lang, st0);
    s.startsInString = IsStringStyle(lang, st0);

    bool leading = true;
    const int n = static_cast<int>(text.size());
    for (int i = 0; i < n; ++i) {
        const char c = text[i];
        if (c == ' ' || c == '\t') continue;
        const int pos = a + i;
        const int st = ed->GetStyleAt(pos);
        if (fam == IndentFamily::Html && c == '<' && (st == wxSTC_H_TAG || st == wxSTC_H_TAGUNKNOWN)) {
            int j = i + 1;
            bool closing = j < n && text[j] == '/';
            if (closing) ++j;
            std::string name;
            while (j < n && (IsWordChar(text[j]) || text[j] == '-' || text[j] == ':' || text[j] == '!'))
                name += static_cast<char>(std::tolower(static_cast<unsigned char>(text[j++])));
            size_t gt = text.find('>', j);
            if (closing) {
                --s.net;
                if (leading) ++s.leadingClosers;
            } else {
                leading = false;
                bool selfClose = gt != std::string::npos && gt > 0 && text[gt - 1] == '/';
                if (!name.empty() && !IsVoidTag(name) && !selfClose) ++s.net;
            }
            if (gt != std::string::npos) i = static_cast<int>(gt);
            continue;
        }
        if (IsCommentStyle(lang, st) || IsStringStyle(lang, st)) {
            leading = false;
            continue;
        }
        if (fam == IndentFamily::Sql && std::isalpha(static_cast<unsigned char>(c)) && (i == 0 || !IsWordChar(text[i - 1]))) {
            int j = i;
            while (j < n && IsWordChar(text[j])) ++j;
            std::string w = Upper(text.substr(i, j - i));
            if (w == "BEGIN" || w == "CASE") {
                ++s.net;
                leading = false;
            } else if (w == "END") {
                std::string after = Upper(Trim(text.substr(j)));
                bool blockEnd = StartsWithWord(after, "IF") || StartsWithWord(after, "LOOP") ||
                                StartsWithWord(after, "WHILE") || StartsWithWord(after, "REPEAT") ||
                                StartsWithWord(after, "FOR");
                if (!blockEnd) {
                    --s.net;
                    if (leading) ++s.leadingClosers;
                }
            } else {
                leading = false;
            }
            i = j - 1;
            continue;
        }
        if ((c == '{' || c == '(' || c == '[') && IsOpAt(ed, lang, pos)) {
            ++s.net;
            leading = false;
        } else if ((c == '}' || c == ')' || c == ']') && IsOpAt(ed, lang, pos)) {
            --s.net;
            if (leading) ++s.leadingClosers;
        } else {
            leading = false;
        }
    }
    return s;
}

void OnNewline(EditorView* ed, Document* d, const LangDef& L) {
    const int line = ed->GetCurrentLine();
    if (line <= 0) return;
    const int prev = line - 1;
    EnsureStyled(ed, ed->GetLineEndPosition(prev));
    const int w = std::max(1, d->indent);
    const int base = ed->GetLineIndentation(prev);
    const std::string t = Trim(ed->LineRaw(prev));
    const int lastPos = LastCodePos(ed, d->lang, prev);
    const int last = lastPos >= 0 ? (ed->GetCharAt(lastPos) & 0xFF) : 0;
    const bool lastIsOp = lastPos >= 0 && IsOpAt(ed, d->lang, lastPos);
    const bool lastOpens = last && std::strchr("{[(", last) && lastIsOp;

    int indent = base;
    bool open = false, htmlOpen = false;
    switch (L.family) {
        case IndentFamily::Brace:
            open = lastOpens;
            break;
        case IndentFamily::Python:
            open = lastOpens || (last == ':' && lastIsOp);
            if (!open && (StartsWithWord(t, "return") || StartsWithWord(t, "pass") || StartsWithWord(t, "break") ||
                          StartsWithWord(t, "continue") || StartsWithWord(t, "raise")))
                indent = std::max(0, base - w);
            break;
        case IndentFamily::Sql: {
            open = last == '(' && lastIsOp;
            const std::string u = Upper(t);
            for (const char* k : {"BEGIN", "THEN", "ELSE", "LOOP", "DECLARE"})
                if (!open && EndsWithWord(u, k)) open = true;
            break;
        }
        case IndentFamily::Yaml:
            if (!t.empty() && t[0] != '#') {
                if (t == "-" || t.compare(0, 2, "- ") == 0) indent = base + 2;  // sejajar dengan isi item
                if (last == ':' || last == '|' || last == '>' || EndsWith(t, "|-") || EndsWith(t, "|+") ||
                    EndsWith(t, ">-") || EndsWith(t, ">+"))
                    indent += w;
            }
            break;
        case IndentFamily::Html:
            htmlOpen = ScanLine(ed, d, prev, IndentFamily::Html).net > 0;
            open = htmlOpen || lastOpens;
            break;
        case IndentFamily::Shell:
            open = lastOpens;
            if (!open) indent = shellindent::AfterNewline(ed, d, prev);
            break;
        case IndentFamily::None:
            break;
    }
    if (open) indent = base + w;
    ed->SetLineIndentation(line, indent);
    int ip = ed->GetLineIndentPosition(line);

    // Enter di antara pasangan {|}  (|)  [|]  <div>|</div> → penutup turun ke baris sendiri.
    const int next = ed->GetCharAt(ip) & 0xFF;
    bool split = open && ((last == '{' && next == '}') || (last == '[' && next == ']') || (last == '(' && next == ')'));
    if (!split && htmlOpen && ed->RawText(ip, std::min(ip + 2, ed->GetLength())) == "</") split = true;
    if (split) {
        ed->InsertText(ip, ed->EolString());
        ed->SetLineIndentation(line + 1, base);
        ip = ed->GetLineIndentPosition(line);
    }
    ed->GotoPos(ip);
}

void OnCloser(EditorView* ed, Document* d) {
    const int pos = ed->GetCurrentPos() - 1;
    if (pos < 0) return;
    const int line = ed->LineFromPosition(pos);
    if (ed->GetLineIndentPosition(line) != pos) return;  // hanya jika penutup = karakter pertama
    EnsureStyled(ed, pos + 1);
    if (!IsOpAt(ed, d->lang, pos)) return;
    const int match = ed->BraceMatch(pos);
    if (match == wxSTC_INVALID_POSITION || match >= pos) return;
    const int target = ed->GetLineIndentation(ed->LineFromPosition(match));
    if (target == ed->GetLineIndentation(line)) return;
    ed->SetLineIndentation(line, target);
    ed->GotoPos(ed->GetLineIndentPosition(line) + 1);
}

void OnHtmlSlash(EditorView* ed, Document* d) {
    const int pos = ed->GetCurrentPos(), line = ed->GetCurrentLine();
    const int ip = ed->GetLineIndentPosition(line);
    if (pos != ip + 2 || ed->RawText(ip, pos) != "</") return;
    EnsureStyled(ed, pos);
    if (IsPhpStyle(ed->GetStyleAt(ip))) return;
    const int cur = ed->GetLineIndentation(line);
    if (cur == 0) return;
    ed->SetLineIndentation(line, std::max(0, cur - std::max(1, d->indent)));
    ed->GotoPos(ed->GetLineIndentPosition(line) + 2);
}

void OnPythonColon(EditorView* ed, Document* d) {
    const int line = ed->GetCurrentLine();
    const std::string t = Trim(ed->LineRaw(line));
    std::vector<const char*> openers;
    if (t == "else:") openers = {"if", "elif", "for", "while", "try", "except"};
    else if (StartsWithWord(t, "elif") && t.back() == ':') openers = {"if", "elif"};
    else if (StartsWithWord(t, "except") && t.back() == ':') openers = {"try", "except"};
    else if (t == "finally:") openers = {"try", "except", "else"};
    else return;
    const int cur = ed->GetLineIndentation(line);
    for (int l = line - 1; l >= 0 && l >= line - 2000; --l) {
        const std::string u = Trim(ed->LineRaw(l));
        if (u.empty() || u[0] == '#') continue;
        const int ind = ed->GetLineIndentation(l);
        if (ind > cur) continue;
        bool isOpener = false;
        for (const char* o : openers) isOpener = isOpener || StartsWithWord(u, o);
        if (isOpener) {
            if (ind != cur) {
                ed->SetLineIndentation(line, ind);
                ed->GotoPos(ed->GetLineEndPosition(line));
            }
            return;
        }
        if (ind < cur) return;
    }
}

void OnSqlEnd(EditorView* ed, Document* d) {
    const int line = ed->GetCurrentLine();
    const int ip = ed->GetLineIndentPosition(line), pos = ed->GetCurrentPos();
    if (pos != ip + 3 || Upper(ed->RawText(ip, pos)) != "END") return;
    const int cur = ed->GetLineIndentation(line);
    if (cur == 0) return;
    ed->SetLineIndentation(line, std::max(0, cur - std::max(1, d->indent)));
    ed->GotoPos(ed->GetLineIndentPosition(line) + 3);
}

bool IsCaseLabel(const std::string& t) {
    if (StartsWithWord(t, "case")) return true;
    if (!StartsWithWord(t, "default")) return false;
    size_t k = t.find_first_not_of(" \t", 7);
    return k != std::string::npos && (t[k] == ':' || t[k] == '-');
}

}  // namespace

namespace indent {

void OnCharAdded(EditorView* ed, Document* d, int ch) {
    if (d->readOnly) return;
    const LangDef& L = GetLang(d->lang);
    const bool newline = ch == '\n' || (ch == '\r' && ed->GetEOLMode() == wxSTC_EOL_CR);
    if (newline) {
        OnNewline(ed, d, L);
    } else if ((ch == '}' || ch == ')' || ch == ']') && L.family != IndentFamily::None &&
               L.family != IndentFamily::Yaml) {
        OnCloser(ed, d);
    } else if (ch == '/' && L.family == IndentFamily::Html) {
        OnHtmlSlash(ed, d);
    } else if (ch == ':' && L.family == IndentFamily::Python) {
        OnPythonColon(ed, d);
    } else if ((ch == 'd' || ch == 'D') && L.family == IndentFamily::Sql) {
        OnSqlEnd(ed, d);
    } else if (L.family == IndentFamily::Shell) {
        shellindent::OnChar(ed, d, ch);
    }
}

void Reindent(EditorView* ed, Document* d, int from, int to) {
    const LangDef& L = GetLang(d->lang);
    const int w = std::max(1, d->indent);
    ed->BeginUndoAction();
    if (L.family == IndentFamily::None || L.family == IndentFamily::Python || L.family == IndentFamily::Yaml) {
        // Indentasi = sintaks: hanya normalisasi tab/spasi sesuai pengaturan dokumen.
        for (int l = from; l <= to; ++l)
            if (ed->GetLineIndentPosition(l) < ed->GetLineEndPosition(l))
                ed->SetLineIndentation(l, ed->GetLineIndentation(l));
        ed->EndUndoAction();
        return;
    }
    if (L.family == IndentFamily::Shell) {
        shellindent::Reindent(ed, d, from, to);
        ed->EndUndoAction();
        return;
    }
    ed->Colourise(0, ed->GetLineEndPosition(to));
    const bool cases = d->lang == LangId::Java || d->lang == LangId::JavaScript || d->lang == LangId::PHP;
    int depth = 0, caseDepth = -1;
    for (int l = 0; l <= to; ++l) {
        LineScan s = ScanLine(ed, d, l, L.family);
        if (!s.blank) {
            const int lineDepth = std::max(0, depth - s.leadingClosers);
            const bool isCase = cases && !s.startsInComment && IsCaseLabel(s.trimmed);
            if (caseDepth >= 0 && lineDepth < caseDepth) caseDepth = -1;
            int extra = 0;
            if (isCase) caseDepth = lineDepth;
            else if (caseDepth >= 0 && lineDepth >= caseDepth) extra = 1;
            if (l >= from && !s.startsInString) {
                int ind = (lineDepth + extra) * w;
                if (s.startsInComment && s.first == '*') ind += 1;  // " * " di dalam /** … */
                if (ed->GetLineIndentation(l) != ind) ed->SetLineIndentation(l, ind);
            }
        }
        depth = std::max(0, depth + s.net);
    }
    ed->EndUndoAction();
}

bool Detect(const char* text, size_t len, bool* useTabs, int* width) {
    int tabLines = 0, spaceLines = 0, prevSpaces = 0;
    int hist[9] = {0};
    size_t i = 0;
    for (int lines = 0; i < len && lines < 2000; ++lines) {
        size_t e = i;
        while (e < len && text[e] != '\n') ++e;
        size_t j = i;
        int spaces = 0;
        bool tab = false;
        while (j < e && (text[j] == ' ' || text[j] == '\t')) {
            if (text[j] == '\t') tab = true;
            else ++spaces;
            ++j;
        }
        bool blank = j >= e || text[j] == '\r';
        if (!blank) {
            if (j > i) {
                if (text[i] == '\t') ++tabLines;
                else if (!tab) ++spaceLines;
            }
            if (!tab) {
                int delta = std::abs(spaces - prevSpaces);
                if (delta >= 2 && delta <= 8 && text[j] != '*') ++hist[delta];
                prevSpaces = spaces;
            }
        }
        i = e + 1;
    }
    if (tabLines == 0 && spaceLines == 0) return false;
    if (tabLines > spaceLines) {
        *useTabs = true;
        *width = 4;
        return true;
    }
    int best = 0;
    for (int k : {4, 2, 8, 3})
        if (hist[k] > hist[best]) best = k;
    if (best == 0) return false;
    *useTabs = false;
    *width = best;
    return true;
}

bool ShellTabIsEight(const char* text, size_t len, int* width) {
    // Buktinya: isi blok yang pembukanya ditulis dengan 4–7 spasi memakai tepat satu tab (dan sebaliknya untuk
    // penutupnya). Bila satu tab berarti 4 kolom, isi itu akan tampak sejajar dengan pembukanya.
    struct Line {
        int spaces = 0, tabs = 0;
        bool opens = false, closes = false, endsClause = false;
        int Columns() const { return tabs * 8 + spaces; }
    } prev;
    int eight = 0, four = 0, hist[9] = {0};
    size_t i = 0;
    for (int lines = 0; i < len && lines < 20000; ++lines) {
        const void* nl = std::memchr(text + i, '\n', len - i);
        const size_t e = nl ? static_cast<const char*>(nl) - text : len;
        Line cur;
        size_t j = i;
        for (; j < e && (text[j] == ' ' || text[j] == '\t'); ++j) {
            if (text[j] == ' ') ++cur.spaces;
            else {
                cur.tabs += cur.spaces / 8 + 1;
                cur.spaces = 0;
            }
        }
        const std::string t = Trim(std::string(text + j, std::min(e - j, size_t{400})));
        i = e + 1;
        if (t.empty()) continue;
        cur.opens = EndsWithWord(t, "then") || EndsWithWord(t, "do") || EndsWithWord(t, "else") || EndsWithWord(t, "in") ||
                    t.back() == '{' || t.back() == '(' || (t.back() == ')' && t.find_first_of("( \t") == std::string::npos);
        cur.closes = StartsWithWord(t, "fi") || StartsWithWord(t, "done") || StartsWithWord(t, "esac") ||
                     StartsWithWord(t, "else") || StartsWithWord(t, "elif") || t[0] == '}' || t[0] == ')';
        cur.endsClause = EndsWith(t, ";;");
        const auto spaced = [](const Line& l) { return l.tabs == 0 && l.spaces >= 4 && l.spaces < 8; };
        const auto oneTab = [](const Line& l) { return l.tabs == 1 && l.spaces == 0; };
        if (spaced(prev) && oneTab(cur)) {
            if (prev.opens) ++eight;
            else if (prev.spaces == 4 && !cur.closes) ++four;
        } else if (oneTab(prev) && spaced(cur)) {
            if (cur.closes || prev.endsClause) ++eight;
            else if (cur.spaces == 4 && !prev.opens) ++four;
        }
        const int deeper = cur.Columns() - prev.Columns();
        if (prev.opens && deeper >= 2 && deeper <= 8) ++hist[deeper];
        prev = cur;
    }
    if (eight <= four) return false;
    int best = 4;
    for (int k : {2, 8, 3})
        if (hist[k] > hist[best]) best = k;
    *width = best;
    return true;
}

}  // namespace indent
