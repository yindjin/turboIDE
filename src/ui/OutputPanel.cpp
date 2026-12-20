#include "ui/OutputPanel.h"

#include "app/Ids.h"
#include "theme/Theme.h"
#include "ui/FlatToolBar.h"

#include <wx/sizer.h>
#include <wx/stc/stc.h>
#include <wx/textctrl.h>

namespace {
constexpr int kMaxLines = 5000;
constexpr int kTrimBy = 1000;
}

OutputPanel::OutputPanel(wxWindow* parent) : wxPanel(parent, wxID_ANY) {
    m_view = new wxStyledTextCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    m_view->SetReadOnly(true);
    m_view->UsePopUp(wxSTC_POPUP_TEXT);
    m_view->SetUndoCollection(false);
    m_view->SetCaretPeriod(0);  // read-only: tanpa timer kedip = tanpa redraw berkala
#if defined(__WXOSX__) || defined(__WXGTK3__)
    m_view->SetBufferedDraw(false);  // toolkit sudah double-buffer; pixmap per-baris Scintilla mubazir
#endif
    m_input = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                             wxTE_PROCESS_ENTER | wxBORDER_NONE);
    m_input->SetHint("stdin — ketik input program lalu Enter (Ctrl+D = EOF)");
    // Tombol digambar sendiri (bukan NSButton native): tanpa layer/IOSurface tambahan di macOS.
    m_tools = new FlatToolBar(this, false);
    m_tools->AddTool(ID_STOP, Icon::Stop, "Stop", "Hentikan program", FlatToolBar::RoleError);
    m_tools->AddTool(ID_CLEAR_OUTPUT, Icon::Close, "Bersihkan", "Bersihkan output");
    m_tools->EnableTool(ID_STOP, false);
    m_tools->SetMinSize(wxSize(FromDIP(200), FromDIP(30)));

    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(m_input, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(8));
    row->Add(m_tools, 0, wxALIGN_CENTER_VERTICAL);
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(m_view, 1, wxEXPAND);
    col->Add(row, 0, wxEXPAND | wxTOP | wxBOTTOM, FromDIP(4));
    SetSizer(col);

    m_input->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) {
        wxString v = m_input->GetValue();
        m_input->Clear();
        if (onInput) onInput(v);
    });
    m_input->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
        if (e.GetKeyCode() == 'D' && e.RawControlDown() && !e.ShiftDown()) {
            if (onEof) onEof();
            return;
        }
        e.Skip();
    });
    m_view->Bind(wxEVT_STC_HOTSPOT_CLICK, [this](wxStyledTextEvent& e) { Jump(e.GetPosition()); });
    m_view->Bind(wxEVT_STC_DOUBLECLICK, [this](wxStyledTextEvent& e) { Jump(e.GetPosition()); e.Skip(); });
    ApplyTheme();
}

void OutputPanel::ApplyTheme() {
    const Theme& t = theme::Current();
    theme::ApplyPlainScintilla(m_view, theme::EditorFont(), t.bg);
    m_view->SetWrapMode(wxSTC_WRAP_NONE);  // tabel hasil SQL tetap rapi
    m_view->SetUseHorizontalScrollBar(true);
    m_view->SetScrollWidthTracking(true);
    m_view->SetScrollWidth(1);
    struct S { int style; wxColour c; bool bold, italic, hot; };
    const S styles[] = {{kOutText, t.text, false, false, false},     {kOutStderr, t.number, false, false, false},
                        {kOutCmd, t.accent, true, false, false},     {kOutInfo, t.comment, false, true, false},
                        {kOutOk, t.success, true, false, false},     {kOutFail, t.error, true, false, false},
                        {kOutLinkErr, t.error, false, false, true},  {kOutLinkWarn, t.warning, false, false, true},
                        {kOutInput, t.subtext, false, true, false}};
    for (const S& s : styles) {
        m_view->StyleSetForeground(s.style, s.c);
        m_view->StyleSetBold(s.style, s.bold);
        m_view->StyleSetItalic(s.style, s.italic);
        m_view->StyleSetHotSpot(s.style, s.hot);
        m_view->StyleSetUnderline(s.style, s.hot);
    }
    theme::ApplyWindowColours(this, t.panel, t.text);
    theme::ApplyWindowColours(m_input, t.bg, t.text);
    m_tools->ApplyTheme();
}

void OutputPanel::Clear() {
    m_view->SetReadOnly(false);
    m_view->ClearAll();
    m_view->SetReadOnly(true);
    m_links.clear();
    m_errors.clear();
    m_trimmed = 0;
}

void OutputPanel::Append(const std::string& utf8, int style) {
    if (utf8.empty()) return;
    const int lines = m_view->GetLineCount();
    const bool atEnd = m_view->GetFirstVisibleLine() + m_view->LinesOnScreen() >= lines - 1;
    m_view->SetReadOnly(false);
    const int start = m_view->GetLength();
    m_view->AppendTextRaw(utf8.data(), static_cast<int>(utf8.size()));
    m_view->StartStyling(start);
    m_view->SetStyling(static_cast<int>(utf8.size()), style);
    m_view->SetReadOnly(true);
    Trim();
    if (atEnd) m_view->ScrollToLine(m_view->GetLineCount());
}

void OutputPanel::AppendLine(const std::string& utf8, int style, const ErrorLoc* loc) {
    const int len = m_view->GetLength();
    if (len > 0 && m_view->GetCharAt(len - 1) != '\n') Append("\n", kOutText);
    const int line = m_view->GetLineCount() - 1 + m_trimmed;
    Append(utf8 + "\n", style);
    if (loc) {
        m_links[line] = *loc;
        if (m_errors.size() < 500) m_errors.push_back(*loc);
    }
}

void OutputPanel::Info(const wxString& text, int style) { AppendLine(text.utf8_string(), style); }

void OutputPanel::Trim() {
    if (m_view->GetLineCount() <= kMaxLines) return;
    m_view->SetReadOnly(false);
    m_view->DeleteRange(0, m_view->PositionFromLine(kTrimBy));
    m_view->SetReadOnly(true);
    m_trimmed += kTrimBy;
    m_links.erase(m_links.begin(), m_links.lower_bound(m_trimmed));
}

void OutputPanel::Jump(int pos) {
    auto it = m_links.find(m_view->LineFromPosition(pos) + m_trimmed);
    if (it != m_links.end() && onJump) onJump(it->second);
}

void OutputPanel::SetRunning(bool running) {
    m_running = running;
    m_tools->EnableTool(ID_STOP, running);
}

void OutputPanel::FocusInput() { m_input->SetFocus(); }

wxString OutputPanel::Text() const { return m_view->GetText(); }
