#include "ai/ChatView.h"

#include "theme/Theme.h"

#include <wx/clipbrd.h>
#include <wx/menu.h>
#include <algorithm>

namespace {
enum { kProse = 0, kUserLabel, kUserText, kBotLabel, kCode, kFence, kInfo, kError, kInline, kHeading };
enum { ID_INSERT = wxID_HIGHEST + 700, ID_REPLACE, ID_COPYCODE, ID_COPY, ID_COPYALL, ID_CLEAR };
constexpr int kMaxBytes = 400000;
}

ChatView::ChatView(wxWindow* parent) : wxStyledTextCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
    SetCodePage(wxSTC_CP_UTF8);
    SetReadOnly(true);
    SetUndoCollection(false);
    UsePopUp(wxSTC_POPUP_NEVER);
    SetCaretStyle(wxSTC_CARETSTYLE_INVISIBLE);
    SetCaretPeriod(0);
#if defined(__WXOSX__) || defined(__WXGTK3__)
    SetBufferedDraw(false);  // toolkit sudah double-buffer; pixmap per-baris Scintilla mubazir
#endif
    Bind(wxEVT_CONTEXT_MENU, &ChatView::OnContextMenu, this);
    ApplyTheme();
}

void ChatView::ApplyTheme() {
    const Theme& t = theme::Current();
    const wxFont ui = theme::UiFont();
    wxFont code = theme::EditorFont();
    code.SetPointSize(std::max(8, code.GetPointSize() - 1));
    theme::ApplyPlainScintilla(this, ui, t.panel);
    StyleSetForeground(kProse, t.text);
    StyleSetForeground(kUserLabel, t.accent);
    StyleSetBold(kUserLabel, true);
    StyleSetForeground(kUserText, t.subtext);
    StyleSetForeground(kBotLabel, t.function);
    StyleSetBold(kBotLabel, true);
    for (int s : {kCode, kFence, kInline}) {
        StyleSetFont(s, code);
        StyleSetBackground(s, t.codeBg == t.panel ? t.bg : t.codeBg);
    }
    StyleSetForeground(kCode, t.text);
    StyleSetEOLFilled(kCode, true);
    StyleSetForeground(kFence, t.comment);
    StyleSetEOLFilled(kFence, true);
    StyleSetForeground(kInline, t.string);
    StyleSetForeground(kInfo, t.comment);
    StyleSetItalic(kInfo, true);
    StyleSetForeground(kError, t.error);
    StyleSetForeground(kHeading, t.text);
    StyleSetBold(kHeading, true);
    SetMarginLeft(FromDIP(10));
    SetMarginRight(FromDIP(10));
}

void ChatView::AppendStyled(const std::string& s, int style) {
    if (s.empty()) return;
    const bool atEnd = GetFirstVisibleLine() + LinesOnScreen() >= GetLineCount() - 1;
    SetReadOnly(false);
    const int start = GetLength();
    AppendTextRaw(s.data(), static_cast<int>(s.size()));
    StartStyling(start);
    SetStyling(static_cast<int>(s.size()), style);
    SetReadOnly(true);
    if (atEnd) ScrollToLine(GetLineCount());
}

void ChatView::EnsureNewline() {
    const int len = GetLength();
    if (len > 0 && GetCharAt(len - 1) != '\n') AppendStyled("\n", kProse);
}

void ChatView::AddUser(const wxString& text) {
    TrimHistory();
    EnsureNewline();
    if (GetLength() > 0) AppendStyled("\n", kProse);
    AppendStyled("Kamu\n", kUserLabel);
    AppendStyled(text.utf8_string() + "\n", kUserText);
}

void ChatView::BeginAssistant(const wxString& name) {
    EnsureNewline();
    AppendStyled("\n" + name.utf8_string() + "\n", kBotLabel);
    m_lineStart = GetLength();
    m_inCode = false;
    m_streaming = true;
}

void ChatView::AppendAssistant(const std::string& utf8) {
    AppendStyled(utf8, kProse);
    RestyleTail();
}

void ChatView::EndAssistant() {
    if (!m_streaming) return;
    EnsureNewline();
    RestyleTail();
    if (m_inCode) m_blocks.push_back({m_codeStart, GetLength()});  // blok kode tidak ditutup
    m_inCode = false;
    m_streaming = false;
}

void ChatView::AddInfo(const std::string& utf8) {
    EnsureNewline();
    RestyleTail();
    AppendStyled(utf8 + "\n", kInfo);
    m_lineStart = GetLength();
}

void ChatView::AddError(const std::string& utf8) {
    EnsureNewline();
    RestyleTail();
    AppendStyled("⚠ " + utf8 + "\n", kError);
    m_lineStart = GetLength();
}

void ChatView::ClearChat() {
    SetReadOnly(false);
    ClearAll();
    SetReadOnly(true);
    m_blocks.clear();
    m_lineStart = m_codeStart = 0;
    m_inCode = m_streaming = false;
}

// Warnai ulang baris-baris sejak m_lineStart; maju hanya pada baris yang lengkap.
void ChatView::RestyleTail() {
    const int len = GetLength();
    if (m_lineStart >= len) return;
    wxCharBuffer buf = GetTextRangeRaw(m_lineStart, len);
    const std::string text(buf.data(), buf.length());
    const int base = m_lineStart;
    size_t off = 0;
    while (off <= text.size()) {
        size_t nl = text.find('\n', off);
        const bool complete = nl != std::string::npos;
        const size_t end = complete ? nl : text.size();
        const std::string line = text.substr(off, end - off);
        const int a = base + static_cast<int>(off);
        const int b = base + static_cast<int>(end) + (complete ? 1 : 0);
        size_t ns = line.find_first_not_of(" \t");
        const bool fence = ns != std::string::npos && line.compare(ns, 3, "```") == 0;
        StartStyling(a);
        if (fence) {
            SetStyling(b - a, kFence);
            if (complete) {
                if (!m_inCode) { m_inCode = true; m_codeStart = b; }
                else { m_inCode = false; m_blocks.push_back({m_codeStart, a}); }
            }
        } else if (m_inCode) {
            SetStyling(b - a, kCode);
        } else {
            SetStyling(b - a, kProse);
            StyleProse(a, line);
        }
        if (!complete) break;
        off = nl + 1;
        m_lineStart = base + static_cast<int>(off);
        if (off == text.size()) break;
    }
}

void ChatView::StyleProse(int a, const std::string& line) {
    size_t ns = line.find_first_not_of(" \t");
    if (ns != std::string::npos && line[ns] == '#') {
        StartStyling(a);
        SetStyling(static_cast<int>(line.size()), kHeading);
        return;
    }
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] != '`') continue;
        size_t j = line.find('`', i + 1);
        if (j == std::string::npos) break;
        StartStyling(a + static_cast<int>(i));
        SetStyling(static_cast<int>(j - i + 1), kInline);
        i = j;
    }
}

void ChatView::TrimHistory() {
    if (GetLength() < kMaxBytes || m_streaming) return;
    const int cut = PositionFromLine(LineFromPosition(GetLength() / 4) + 1);
    SetReadOnly(false);
    DeleteRange(0, cut);
    SetReadOnly(true);
    std::vector<Block> kept;
    for (const Block& b : m_blocks)
        if (b.start >= cut) kept.push_back({b.start - cut, b.end - cut});
    m_blocks.swap(kept);
    m_lineStart = std::max(0, m_lineStart - cut);
}

int ChatView::BlockAt(int pos) const {
    for (size_t i = 0; i < m_blocks.size(); ++i)
        if (pos >= m_blocks[i].start && pos <= m_blocks[i].end) return static_cast<int>(i);
    return -1;
}

void ChatView::OnContextMenu(wxContextMenuEvent& e) {
    wxPoint p = e.GetPosition() == wxDefaultPosition ? PointFromPosition(GetCurrentPos()) : ScreenToClient(e.GetPosition());
    const int block = BlockAt(PositionFromPoint(p));
    wxMenu m;
    if (block >= 0) {
        m.Append(ID_INSERT, "Sisipkan kode di kursor editor");
        m.Append(ID_REPLACE, "Ganti seleksi editor dengan kode ini");
        m.Append(ID_COPYCODE, "Salin kode");
        m.AppendSeparator();
    }
    m.Append(ID_COPY, "Salin");
    m.Enable(ID_COPY, GetSelectionStart() != GetSelectionEnd());
    m.Append(ID_COPYALL, "Salin semua");
    m.Append(ID_CLEAR, "Bersihkan chat");
    const int id = GetPopupMenuSelectionFromUser(m, p);
    wxString code = block >= 0 ? GetTextRange(m_blocks[block].start, m_blocks[block].end) : wxString();
    if (code.EndsWith("\n")) code.RemoveLast();
    switch (id) {
        case ID_INSERT: if (onCodeAction) onCodeAction(code, InsertAtCursor); break;
        case ID_REPLACE: if (onCodeAction) onCodeAction(code, ReplaceSelection); break;
        case ID_COPYCODE: if (onCodeAction) onCodeAction(code, CopyCode); break;
        case ID_COPY: Copy(); break;
        case ID_COPYALL:
            if (wxTheClipboard->Open()) {
                wxTheClipboard->SetData(new wxTextDataObject(GetText()));
                wxTheClipboard->Close();
            }
            break;
        case ID_CLEAR: ClearChat(); break;
        default: break;
    }
}
