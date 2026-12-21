#include "git/GitHistory.h"

#include "git/Git.h"
#include "theme/Theme.h"
#include "util/Platform.h"

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/filename.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>
#include <wx/utils.h>

#include <string>
#include <utility>

namespace {

enum { kText = 0, kGraph, kHash, kRefs, kMeta, kHead };

wxStyledTextCtrl* MakeView(wxWindow* parent) {
    auto* v = new wxStyledTextCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    v->SetCodePage(wxSTC_CP_UTF8);
#if defined(__WXOSX__) || defined(__WXGTK3__)
    v->SetBufferedDraw(false);  // seperti editor: toolkit sudah double-buffer
#endif
    v->SetCaretStyle(wxSTC_CARETSTYLE_INVISIBLE);
    v->UsePopUp(wxSTC_POPUP_TEXT);
    v->SetReadOnly(true);
    return v;
}

void Style(wxStyledTextCtrl* v) {
    const Theme& t = theme::Current();
    theme::ApplyPlainScintilla(v, theme::EditorFont(), t.bg);
    v->SetWrapMode(wxSTC_WRAP_NONE);
    v->SetUseHorizontalScrollBar(true);
    v->SetScrollWidthTracking(true);
    v->SetScrollWidth(1);
    v->SetCaretLineVisible(true);  // baris commit yang dipilih
    v->SetCaretLineBackground(t.lineHi);
    struct S {
        int style;
        wxColour c;
        bool bold;
    };
    const S styles[] = {{kText, t.text, false},    {kGraph, t.accent, false}, {kHash, t.subtext, false},
                        {kRefs, t.success, true},  {kMeta, t.comment, false}, {kHead, t.accent, true}};
    for (const S& s : styles) {
        v->StyleSetForeground(s.style, s.c);
        v->StyleSetBold(s.style, s.bold);
    }
}

// Teks UTF-8 + potongan style, ditulis ke kontrol sekali jalan.
struct Writer {
    std::string text;
    std::vector<std::pair<int, int>> runs;
    void Add(const wxString& s, int style) {
        const std::string u = s.utf8_string();
        if (u.empty()) return;
        text += u;
        runs.push_back({static_cast<int>(u.size()), style});
    }
    void Put(wxStyledTextCtrl* v) const {
        v->SetReadOnly(false);
        v->ClearAll();
        v->AppendTextRaw(text.data(), static_cast<int>(text.size()));
        v->StartStyling(0);
        for (const auto& r : runs) v->SetStyling(r.first, r.second);
        v->SetReadOnly(true);
        v->GotoPos(0);
    }
};

}  // namespace

GitHistoryFrame::GitHistoryFrame(wxWindow* parent, const wxString& root, std::function<void(const wxString&)> openFile)
    : wxFrame(parent, wxID_ANY, "Git — History", wxDefaultPosition, wxDefaultSize,
              wxDEFAULT_FRAME_STYLE | wxFRAME_FLOAT_ON_PARENT),
      m_root(root),
      m_openFile(std::move(openFile)) {
    m_panel = new wxPanel(this);
    const int gap = FromDIP(8);
    auto* bar = new wxBoxSizer(wxHORIZONTAL);
    const wxString modes[] = {"Semua branch", "Branch aktif", "Pergerakan HEAD (reflog)"};
    m_mode = new wxChoice(m_panel, wxID_ANY, wxDefaultPosition, wxDefaultSize, 3, modes);
    m_mode->SetSelection(0);
    auto* reload = new wxButton(m_panel, wxID_ANY, "Muat ulang");
    m_info = new wxStaticText(m_panel, wxID_ANY, wxEmptyString);
    bar->Add(m_mode, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap);
    bar->Add(reload, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap);
    bar->Add(m_info, 1, wxALIGN_CENTER_VERTICAL);
    auto* split = new wxSplitterWindow(m_panel, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                       wxSP_LIVE_UPDATE | wxSP_NOBORDER);
    m_log = MakeView(split);
    m_detail = MakeView(split);
    split->SetMinimumPaneSize(FromDIP(80));
    split->SetSashGravity(0.55);
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(bar, 0, wxEXPAND | wxALL, gap);
    top->Add(split, 1, wxEXPAND);
    m_panel->SetSizer(top);
    SetSize(FromDIP(wxSize(960, 680)));
    CentreOnParent();
    m_panel->Layout();  // ukuran splitter sudah final: pembagian 55% / 45% benar sejak awal
    split->SplitHorizontally(m_log, m_detail, split->GetClientSize().y * 55 / 100);
    ApplyTheme();

    m_mode->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { Reload(); });
    reload->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Reload(); });
    m_log->Bind(wxEVT_STC_UPDATEUI, [this](wxStyledTextEvent& e) {
        e.Skip();
        const int line = m_log->GetCurrentLine();
        if (line >= 0 && line < static_cast<int>(m_lineHash.size())) ShowCommit(m_lineHash[line]);
    });
    m_detail->Bind(wxEVT_STC_DOUBLECLICK, [this](wxStyledTextEvent& e) {
        OpenDetailLine(e.GetLine());
        e.Skip();
    });
    platform::FlattenWindowLayers(this);  // macOS: satu layer seperti jendela utama
    Reload();
}

void GitHistoryFrame::ApplyTheme() {
    const Theme& t = theme::Current();
    Style(m_log);
    Style(m_detail);
    theme::ApplyWindowColours(m_panel, t.panel, t.text);
    m_panel->Refresh();
}

void GitHistoryFrame::SetRoot(const wxString& root) {
    if (root == m_root) return;
    m_root = root;
    Reload();
}

void GitHistoryFrame::Reload() {
    wxBusyCursor busy;
    const git::Head head = git::ReadHead(m_root);
    m_info->SetLabelText(m_root.empty() ? wxString("Bukan repository git")
                                        : wxFileName(m_root).GetFullName() + " · " + head.Label());
    Writer w;
    m_lineHash.clear();
    std::string out;
    const int mode = m_mode->GetSelection();
    if (m_root.empty()) {
        w.Add("Buka folder proyek yang berupa repository git.", kMeta);
    } else if (mode == 2) {
        git::Query(m_root, {"reflog", "-n", "300", "--date=relative", "--format=%h%x1f%gs%x1f%gd"}, &out);
        for (const git::RefLogLine& l : git::ParseReflog(out)) {
            w.Add(l.hash + "  ", kHash);
            w.Add(l.action, kText);
            w.Add("  · " + l.when + "\n", kMeta);
            m_lineHash.push_back(l.hash);
        }
    } else {
        std::vector<wxString> args = {"log", "--graph", "--date-order", "-n", "300",
                                      "--format=%x1f%h%x1f%D%x1f%s%x1f%an%x1f%ar"};
        if (mode == 0) args.push_back("--all");
        git::Query(m_root, args, &out);
        for (const git::LogLine& l : git::ParseGraphLog(out)) {
            w.Add(git::PrettyGraph(l.graph), kGraph);
            if (!l.hash.empty()) {
                w.Add(l.hash + "  ", kHash);
                if (!l.refs.empty()) w.Add("(" + l.refs + ")  ", l.refs.StartsWith("HEAD") ? kHead : kRefs);
                w.Add(l.subject, kText);
                w.Add("  · " + l.author + ", " + l.when, kMeta);
            }
            w.Add("\n", kText);
            m_lineHash.push_back(l.hash);
        }
    }
    if (!m_root.empty() && m_lineHash.empty()) w.Add("Belum ada commit.", kMeta);
    w.Put(m_log);
    m_shown.clear();
    Writer none;
    none.Put(m_detail);
    for (size_t i = 0; i < m_lineHash.size(); ++i)
        if (!m_lineHash[i].empty()) {
            m_log->GotoLine(static_cast<int>(i));
            ShowCommit(m_lineHash[i]);
            break;
        }
}

void GitHistoryFrame::ShowCommit(const wxString& hash) {
    if (hash.empty() || hash == m_shown) return;
    m_shown = hash;
    std::string out;
    git::Query(m_root, {"show", "--stat=120", "--format=fuller", "--no-color", hash}, &out);
    Writer w;
    size_t pos = 0;
    while (pos < out.size()) {
        size_t nl = out.find('\n', pos);
        if (nl == std::string::npos) nl = out.size();
        const wxString line = wxString::FromUTF8(out.substr(pos, nl - pos));
        pos = nl + 1;
        int style = kText;
        if (line.StartsWith("commit ")) style = kHead;
        else if (line.StartsWith("Author") || line.StartsWith("Commit") || line.StartsWith("Merge:")) style = kMeta;
        w.Add(line + "\n", style);
    }
    w.Put(m_detail);
}

// Baris stat " path/ke/file | 12 ++--": buka file versi working tree di editor.
void GitHistoryFrame::OpenDetailLine(int line) {
    const wxString text = m_detail->GetLine(line);
    const int bar = text.Find(" | ");
    if (bar == wxNOT_FOUND) return;
    wxString path = text.Left(bar).Trim().Trim(false);
    if (path.empty() || path.StartsWith("...") || path.Contains("=>")) return;  // disingkat / rename
    const wxString full = m_root + wxFileName::GetPathSeparator() + path;
    if (wxFileName::FileExists(full) && m_openFile) m_openFile(full);
}
