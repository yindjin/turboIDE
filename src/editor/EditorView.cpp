#include "editor/EditorView.h"

#include "editor/Indent.h"
#include "lang/LineStyler.h"
#include "theme/Theme.h"
#include "util/Config.h"

#include <algorithm>
#include <cstring>

EditorView::EditorView(wxWindow* parent)
    : wxStyledTextCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
    // Dokumen awal milik kontrol dipakai sebagai "kosong" saat tidak ada tab.
    m_blank = GetDocPointer();
    AddRefDocument(m_blank);

    SetCodePage(wxSTC_CP_UTF8);
#if defined(__WXOSX__) || defined(__WXGTK3__)
    SetBufferedDraw(false);  // toolkit sudah double-buffer; pixmap per-baris Scintilla mubazir
#endif
    SetIdleStyling(wxSTC_IDLESTYLING_TOVISIBLE);  // highlight hanya area terlihat
    SetLayoutCache(wxSTC_CACHE_PAGE);              // cache layout per halaman, bukan per dokumen
    SetIndentationGuides(wxSTC_IV_LOOKBOTH);
    SetAutomaticFold(wxSTC_AUTOMATICFOLD_SHOW | wxSTC_AUTOMATICFOLD_CLICK | wxSTC_AUTOMATICFOLD_CHANGE);
    SetFoldFlags(wxSTC_FOLDFLAG_LINEAFTER_CONTRACTED);
    SetMultipleSelection(true);
    SetAdditionalSelectionTyping(true);
    SetMultiPaste(wxSTC_MULTIPASTE_EACH);
    SetScrollWidthTracking(true);
    SetScrollWidth(1);
    SetExtraAscent(FromDIP(1));
    SetExtraDescent(FromDIP(1));
    SetModEventMask(wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT);
    UsePopUp(wxSTC_POPUP_TEXT);
#ifdef __WXOSX__
    // Kursor berkedip memaksa macOS menyimpan buffer layer ganda (+25 MB); default solid.
    if (!config::Bool("editor/caret_blink", false)) SetCaretPeriod(0);
#endif
    theme::ApplyEditor(this, LangId::Plain, true);

    Bind(wxEVT_STC_CHARADDED, &EditorView::OnCharAdded, this);
    Bind(wxEVT_STC_STYLENEEDED, &EditorView::OnStyleNeeded, this);
    Bind(wxEVT_STC_UPDATEUI, &EditorView::OnUpdateUI, this);
    Bind(wxEVT_STC_MODIFIED, &EditorView::OnModified, this);
    Bind(wxEVT_STC_ZOOM, [this](wxStyledTextEvent& e) { UpdateLineNumberWidth(true); e.Skip(); });
    Bind(wxEVT_STC_SAVEPOINTLEFT, [this](wxStyledTextEvent& e) {
        if (m_doc && !m_doc->modified) {
            m_doc->modified = true;
            if (onModifiedChanged) onModifiedChanged(m_doc);
        }
        e.Skip();
    });
    Bind(wxEVT_STC_SAVEPOINTREACHED, [this](wxStyledTextEvent& e) {
        if (m_doc && m_doc->modified) {
            m_doc->modified = false;
            if (onModifiedChanged) onModifiedChanged(m_doc);
        }
        e.Skip();
    });
}

EditorView::~EditorView() {
    if (m_blank) ReleaseDocument(m_blank);
}

void* EditorView::NewSciDoc() { return CreateDocument(); }

void EditorView::FreeSciDoc(Document* d) {
    if (!d || !d->sci) return;
    if (GetDocPointer() == d->sci) SetDocPointer(m_blank);
    if (m_doc == d) m_doc = nullptr;
    ReleaseDocument(d->sci);
    d->sci = nullptr;
    d->lexerApplied = -1;
}

void EditorView::ShowDoc(Document* d) {
    if (d && !d->sci) d->sci = NewSciDoc();
    void* target = d ? d->sci : m_blank;
    if (m_doc == d && GetDocPointer() == target) return;
    if (m_doc && GetDocPointer() == m_doc->sci) SaveViewState();
    m_doc = d;
    SetDocPointer(target);
    if (!d) {
        theme::ApplyEditor(this, LangId::Plain, true);
        return;
    }
    ApplyDocSettings(d);
    if (d->lexerApplied != static_cast<int>(d->lang)) ApplyLexer(d);
    theme::ApplyEditor(this, d->large ? LangId::Plain : d->lang, true);
    UpdateLineNumberWidth(true);
    RestoreViewState();
}

bool EditorView::Load(Document* d, wxString* err, bool allowBinary) {
    // Diambil sebelum isinya dibaca: tulisan program lain di antaranya tetap terlihat sebagai perubahan.
    const long long size = FileSize(d->path);
    const wxDateTime mtime = FileMTime(d->path);
    if (size < 0) {
        if (err) *err = "file tidak ditemukan";
        return false;
    }
    LoadedFile lf;
    if (!ReadTextFile(d->path, &lf, err)) return false;
    if (lf.binary && !allowBinary) {
        if (err) *err = kBinaryError;
        return false;
    }
    const bool reload = d->loaded && d->sci;
    if (!d->loaded) {
        d->lang = DetectLang(d->path, lf.utf8.data(), lf.utf8.size(), sqlFallback);
        d->lexerApplied = -1;
        bool tabs = false;
        int width = 0;
        d->tabWidth = 0;
        if (d->lang == LangId::Shell && indent::ShellTabIsEight(lf.utf8.data(), lf.utf8.size(), &width)) {
            d->useTabs = true;
            d->indent = width;
            d->tabWidth = 8;
        } else if (indent::Detect(lf.utf8.data(), lf.utf8.size(), &tabs, &width)) {
            d->useTabs = tabs;
            d->indent = width;
        } else {
            d->useTabs = false;
            d->indent = GetLang(d->lang).indentWidth;
        }
    }
    d->large = size > 20LL * 1024 * 1024;
    d->readOnly = size > 200LL * 1024 * 1024;
    d->enc = lf.enc;
    d->eol = d->lang == LangId::Shell && lf.utf8.find('\n') == std::string::npos ? wxSTC_EOL_LF : lf.eol;

    ShowDoc(d);
    // Dimuat ulang: kursor dan posisi gulir tetap di baris yang sama.
    const int line = GetCurrentLine(), col = GetColumn(GetCurrentPos());
    const int top = DocLineFromVisible(GetFirstVisibleLine()), x = GetXOffset();
    const int selectionEnd = std::max(GetCurrentPos(), GetAnchor());
    SetReadOnly(false);
    const int same = ReplaceChanged(lf.utf8);
    lf.utf8.clear();
    lf.utf8.shrink_to_fit();
    EmptyUndoBuffer();
    SetSavePoint();
    ApplyDocSettings(d);
    d->loaded = true;
    d->modified = false;
    d->reloadFailed = false;
    d->mtime = mtime;
    d->diskSize = size;
    if (reload) {
        if (selectionEnd > same) GoToLine(line, col);
        SetFirstVisibleLine(VisibleFromDocLine(top));
        SetXOffset(x);
    } else if (d->pendingLine >= 0) {
        GoToLine(d->pendingLine);
        d->pendingLine = -1;
    } else {
        GotoPos(0);
    }
    UpdateLineNumberWidth(true);
    if (onModifiedChanged) onModifiedChanged(d);
    return true;
}

// Ganti isi dokumen dengan `text`, tapi hanya bagian yang berbeda: warna dan lipatan di luar bagian itu tetap,
// jadi log yang terus bertambah tidak berkedip. Hasil = panjang bagian awal yang tidak berubah.
int EditorView::ReplaceChanged(const std::string& text) {
    const size_t old = static_cast<size_t>(GetLength()), now = text.size(), both = std::min(old, now);
    const char* const was = GetCharacterPointer();
    const auto inside = [](char c) { return (c & 0xC0) == 0x80; };  // di tengah karakter UTF-8
    size_t head = 0, tail = 0;
    while (head < both && was[head] == text[head]) ++head;
    while (head > 0 && ((head < old && inside(was[head])) || (head < now && inside(text[head])))) --head;
    while (tail < both - head && was[old - tail - 1] == text[now - tail - 1]) ++tail;
    while (tail > 0 && inside(text[now - tail])) --tail;
    // Tanpa event (wx menyalin teksnya, 8 byte per karakter) dan tanpa catatan Undo: hemat 9× ukuran file.
    const int events = GetModEventMask();
    SetModEventMask(0);
    SetUndoCollection(false);
    SetTargetRange(static_cast<int>(head), static_cast<int>(old - tail));
    ReplaceTargetRaw(text.data() + head, static_cast<int>(now - head - tail));
    SetUndoCollection(true);
    SetModEventMask(events);
    return static_cast<int>(head);
}

bool EditorView::Save(Document* d, const wxString& path, wxString* err) {
    Document* prev = m_doc;
    bool switched = m_doc != d;
    if (switched) {
        Freeze();
        ShowDoc(d);
    }
    // Skrip shell baru selalu LF, juga di Windows: shell di Linux dan macOS menolak CRLF.
    if (d->path.empty() && d->eol != wxSTC_EOL_LF) {
        const std::string head = RawText(0, std::min(GetLength(), 256));
        if (DetectLang(path, head.data(), head.size(), sqlFallback) == LangId::Shell) SetEolMode(d, wxSTC_EOL_LF);
    }
    bool ok = WriteTextFile(path, GetCharacterPointer(), static_cast<size_t>(GetLength()), d->enc, err);
    if (ok) {
        SetSavePoint();
        d->path = path;
        d->mtime = FileMTime(path);
        d->diskSize = FileSize(path);
        d->modified = false;
    }
    if (switched) {
        ShowDoc(prev);
        Thaw();
    }
    return ok;
}

void EditorView::SetLanguage(Document* d, LangId lang) {
    d->lang = lang;
    d->lexerApplied = -1;
    if (d == m_doc) {
        ApplyLexer(d);
        theme::ApplyEditor(this, d->large ? LangId::Plain : lang, true);
        UpdateLineNumberWidth(true);
    }
}

void EditorView::SetIndentStyle(Document* d, bool useTabs, int width, bool convert) {
    d->useTabs = useTabs;
    d->indent = width;
    if (d != m_doc) return;
    ApplyDocSettings(d);
    if (!convert) return;
    BeginUndoAction();
    for (int l = 0; l < GetLineCount(); ++l) {
        int ind = GetLineIndentation(l);
        if (ind > 0 && GetLineIndentPosition(l) < GetLineEndPosition(l)) SetLineIndentation(l, ind);
    }
    EndUndoAction();
}

void EditorView::SetEolMode(Document* d, int eol) {
    d->eol = eol;
    if (d != m_doc) return;
    SetEOLMode(eol);
    ConvertEOLs(eol);
}

void EditorView::ApplyTheme() {
    theme::ApplyEditor(this, m_doc ? (m_doc->large ? LangId::Plain : m_doc->lang) : LangId::Plain, true);
    UpdateLineNumberWidth(true);
}

void EditorView::SaveViewState() {
    m_doc->caret = GetCurrentPos();
    m_doc->anchor = GetAnchor();
    m_doc->firstLine = GetFirstVisibleLine();
    m_doc->xOffset = GetXOffset();
}

void EditorView::RestoreViewState() {
    int len = GetLength();
    SetSelection(std::min(m_doc->anchor, len), std::min(m_doc->caret, len));
    SetFirstVisibleLine(m_doc->firstLine);
    SetXOffset(m_doc->xOffset);
}

void EditorView::ApplyLexer(Document* d) {
    const LangDef& L = GetLang(d->large ? LangId::Plain : d->lang);
    SetLexer(L.lexer);
    for (size_t i = 0; i < L.keywords.size(); ++i) SetKeyWords(static_cast<int>(i), wxString::FromAscii(L.keywords[i]));
    for (const auto& p : L.props) SetProperty(p.first, p.second);
    d->lexerApplied = static_cast<int>(d->lang);
}

void EditorView::ApplyDocSettings(Document* d) {
    SetCodePage(wxSTC_CP_UTF8);  // dokumen baru dari CreateDocument() belum UTF-8
    SetEOLMode(d->eol);
    SetUseTabs(d->useTabs);
    SetTabWidth(d->tabWidth > 0 ? d->tabWidth : d->indent);
    SetIndent(d->indent);
    SetTabIndents(true);
    SetBackSpaceUnIndents(true);
    SetReadOnly(d->readOnly);
}

void EditorView::UpdateLineNumberWidth(bool force) {
    int lines = GetLineCount(), digits = 1;
    while (lines >= 10) { lines /= 10; ++digits; }
    digits = std::max(digits, 3);
    if (!force && digits == m_lineDigits) return;
    m_lineDigits = digits;
    SetMarginWidth(theme::kMarginNumbers, TextWidth(wxSTC_STYLE_LINENUMBER, wxString('9', digits + 1)));
}

void EditorView::GoToLine(int line, int col) {
    line = std::max(0, std::min(line, GetLineCount() - 1));
    EnsureVisibleEnforcePolicy(line);
    GotoPos(col > 0 ? FindColumn(line, col) : PositionFromLine(line));
    int vis = VisibleFromDocLine(line);
    int first = GetFirstVisibleLine(), screen = LinesOnScreen();
    if (vis < first || vis > first + screen - 2) SetFirstVisibleLine(std::max(0, vis - screen / 3));
}

void EditorView::MarkError(int line) { MarkerAdd(line, theme::kMarkError); }
void EditorView::ClearErrorMarks() { MarkerDeleteAll(theme::kMarkError); }

int EditorView::ReplaceAll(const wxString& what, const wxString& with, int sciFlags) {
    if (what.empty()) return 0;
    SetSearchFlags(sciFlags);
    BeginUndoAction();
    int count = 0;
    int from = 0;
    for (;;) {
        SetTargetRange(from, GetLength());
        if (SearchInTarget(what) < 0) break;
        // Maju sebesar panjang pengganti (boleh 0): teks hasil penggantian tidak dicari
        // ulang, dan kecocokan yang bersebelahan ("aaaa" → "") tidak terlewat.
        const int len = ReplaceTarget(with);
        from = GetTargetStart() + len;
        if (++count > 1000000) break;
    }
    EndUndoAction();
    return count;
}

std::string EditorView::RawText(int start, int end) {
    if (end <= start) return {};
    wxCharBuffer b = GetTextRangeRaw(start, end);
    return std::string(b.data(), b.length());
}

std::string EditorView::LineRaw(int line) { return RawText(PositionFromLine(line), GetLineEndPosition(line)); }

wxString EditorView::EolString() const {
    switch (GetEOLMode()) {
        case wxSTC_EOL_CRLF: return "\r\n";
        case wxSTC_EOL_CR: return "\r";
        default: return "\n";
    }
}

void EditorView::OnCharAdded(wxStyledTextEvent& e) {
    if (m_doc && GetSelections() == 1) indent::OnCharAdded(this, m_doc, e.GetKey());
    e.Skip();
}

// Markdown dan log tidak memakai lexer Scintilla: warnai baris-baris yang diminta.
void EditorView::OnStyleNeeded(wxStyledTextEvent& e) {
    if (!m_doc || m_doc->large) return;
    int line = LineFromPosition(GetEndStyled());
    const int next = LineFromPosition(e.GetPosition()) + 1;
    const int end = next < GetLineCount() ? PositionFromLine(next) : GetLength();
    if (m_doc->lang == LangId::Log) {
        const int begin = PositionFromLine(line);
        std::string styles(static_cast<size_t>(std::max(0, end - begin)), '\0');
        if (styles.empty()) return;
        logfile::Colour(GetRangePointer(begin, end - begin), styles.size(), &styles[0]);
        StartStyling(begin);
        SetStyleBytes(static_cast<int>(styles.size()), &styles[0]);
    } else if (m_doc->lang == LangId::Markdown) {
        // Baris di atasnya bisa ikut berubah (judul "====", tebal yang baru ditutup), jadi mundur ke awal bloknya.
        if (line > 0) --line;
        while (line > 0 && !(GetLineState(line) & markdown::kBlockStart)) --line;
        const int begin = PositionFromLine(line);
        markdown::Coloured r = markdown::Colour(GetCharacterPointer(), static_cast<size_t>(GetLength()),
                                                static_cast<size_t>(begin), static_cast<size_t>(end),
                                                line > 0 ? GetLineState(line) : 0);
        if (r.styles.empty()) return;
        for (int state : r.states)
            if (line < GetLineCount()) SetLineState(line++, state);
        StartStyling(begin);
        SetStyleBytes(static_cast<int>(r.styles.size()), &r.styles[0]);
    }
}

void EditorView::OnUpdateUI(wxStyledTextEvent& e) {
    LangId lang = m_doc ? m_doc->lang : LangId::Plain;
    bool styled = !GetLang(lang).operatorStyles.empty();
    int len = GetLength();
    auto isBrace = [&](int p) {
        if (p < 0 || p >= len) return false;
        int c = GetCharAt(p) & 0xFF;
        if (c == 0 || !std::strchr("()[]{}", c)) return false;
        return !styled || IsOperatorStyle(lang, GetStyleAt(p));
    };
    int pos = GetCurrentPos(), brace = -1;
    if (isBrace(pos - 1)) brace = pos - 1;
    else if (isBrace(pos)) brace = pos;
    if (brace >= 0) {
        // Kurung tanpa pasangan hanya salah di kode: "1) teks", ":)", dan pola case "start)" di shell tidak.
        int match = BraceMatch(brace);
        const bool alone = !styled || (lang == LangId::Shell && GetCharAt(brace) == ')');
        if (match == wxSTC_INVALID_POSITION && !alone) BraceBadLight(brace);
        else BraceHighlight(match == wxSTC_INVALID_POSITION ? match : brace, match);
    } else {
        BraceHighlight(wxSTC_INVALID_POSITION, wxSTC_INVALID_POSITION);
    }
    if (onUiUpdate) onUiUpdate();
    e.Skip();
}

void EditorView::OnModified(wxStyledTextEvent& e) {
    if (e.GetLinesAdded() != 0) UpdateLineNumberWidth(false);
    e.Skip();
}

// --- komentar ---------------------------------------------------------------

bool EditorView::ToggleComment() {
    if (!m_doc || m_doc->readOnly) return true;
    const LangDef& L = GetLang(m_doc->lang);
    int s = GetSelectionStart(), e = GetSelectionEnd();
    int l1 = LineFromPosition(s), l2 = LineFromPosition(e);
    if (l2 > l1 && e == PositionFromLine(l2)) --l2;

    bool html = m_doc->lang == LangId::HTML;
    if (m_doc->lang == LangId::PHP) {
        Colourise(PositionFromLine(l1), GetLineEndPosition(l1));
        html = !IsPhpStyle(GetStyleAt(GetLineIndentPosition(l1)));
    }
    BeginUndoAction();
    if (html) ToggleBlockComment(l1, l2, "<!--", "-->");
    else if (L.lineComment) ToggleLineComment(l1, l2, wxString::FromAscii(L.lineComment));
    else if (L.blockStart) ToggleBlockComment(l1, l2, L.blockStart, L.blockEnd);
    EndUndoAction();
    return html || L.lineComment || L.blockStart;
}

void EditorView::ToggleLineComment(int l1, int l2, const wxString& token) {
    wxString tok = token;
    tok.Trim();
    std::string t = tok.ToStdString();
    bool all = true;
    int minIndent = -1;
    for (int l = l1; l <= l2; ++l) {
        int p = GetLineIndentPosition(l);
        if (p >= GetLineEndPosition(l)) continue;  // baris kosong
        if (RawText(p, std::min(p + static_cast<int>(t.size()), GetLineEndPosition(l))) != t) all = false;
        int ind = GetLineIndentation(l);
        minIndent = minIndent < 0 ? ind : std::min(minIndent, ind);
    }
    if (minIndent < 0) return;
    for (int l = l2; l >= l1; --l) {
        int p = GetLineIndentPosition(l), end = GetLineEndPosition(l);
        if (p >= end) continue;
        if (all) {
            int n = static_cast<int>(t.size());
            if (p + n < end && GetCharAt(p + n) == ' ') ++n;
            DeleteRange(p, n);
        } else {
            InsertText(FindColumn(l, minIndent), tok + " ");
        }
    }
}

void EditorView::ToggleBlockComment(int l1, int l2, const wxString& open, const wxString& close) {
    int a = GetLineIndentPosition(l1), b = GetLineEndPosition(l2);
    std::string text = RawText(a, b);
    std::string o = open.ToStdString(), c = close.ToStdString();
    size_t trimEnd = text.find_last_not_of(" \t");
    if (text.compare(0, o.size(), o) == 0 && trimEnd != std::string::npos && trimEnd + 1 >= c.size() &&
        text.compare(trimEnd + 1 - c.size(), c.size(), c) == 0) {
        int closeAt = a + static_cast<int>(trimEnd + 1 - c.size());
        int closeLen = static_cast<int>(c.size());
        if (closeAt > a && GetCharAt(closeAt - 1) == ' ') { --closeAt; ++closeLen; }
        DeleteRange(closeAt, closeLen);
        int openLen = static_cast<int>(o.size());
        if (GetCharAt(a + openLen) == ' ') ++openLen;
        DeleteRange(a, openLen);
    } else {
        InsertText(b, " " + close);
        InsertText(a, open + " ");
    }
}

void EditorView::Reindent() {
    if (!m_doc || m_doc->readOnly) return;
    int s = GetSelectionStart(), e = GetSelectionEnd();
    int l1 = 0, l2 = GetLineCount() - 1;
    if (s != e) {
        l1 = LineFromPosition(s);
        l2 = LineFromPosition(e);
        if (l2 > l1 && e == PositionFromLine(l2)) --l2;
    }
    indent::Reindent(this, m_doc, l1, l2);
}
