#include "app/MainFrame.h"

#include "ai/ApiBackend.h"
#include "ai/LoginDialog.h"
#include "app/Ids.h"
#include "build/Runner.h"
#include "build/SshTunnel.h"
#include "git/GitHistory.h"
#include "editor/EditorView.h"
#include "term/TermView.h"
#include "theme/Theme.h"
#include "ui/Dialogs.h"
#include "ui/FlatToolBar.h"
#include "ui/OutputPanel.h"
#include "ui/ProjectTree.h"
#include "ui/StatusBar.h"
#include "ui/TabBar.h"
#include "util/Config.h"
#include "util/MemoryStat.h"
#include "util/Platform.h"
#include "util/ShellEnv.h"

#include <wx/aboutdlg.h>
#include <wx/aui/dockart.h>
#include <wx/app.h>
#include <wx/clipbrd.h>
#include <wx/crt.h>
#include <wx/dcbuffer.h>
#include <wx/dirdlg.h>
#include <wx/dnd.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/persist/toplevel.h>
#include <wx/sizer.h>
#include <wx/stopwatch.h>
#include <wx/textdlg.h>

#include <algorithm>
#include <string>
#include <utility>

void SetAppExitCode(int code);  // App.cpp

// --- panel sambutan (saat tidak ada tab) --------------------------------------

class WelcomePanel : public wxWindow {
public:
    explicit WelcomePanel(wxWindow* parent) : wxWindow(parent, wxID_ANY) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) { Paint(); });
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
        Bind(wxEVT_LEFT_DCLICK, [this](wxMouseEvent&) {
            wxCommandEvent ev(wxEVT_MENU, wxID_NEW);
            wxPostEvent(wxGetTopLevelParent(this), ev);
        });
    }

private:
    void Paint() {
        wxAutoBufferedPaintDC dc(this);
        const Theme& t = theme::Current();
        dc.SetBackground(wxBrush(t.bg));
        dc.Clear();
        const wxSize sz = GetClientSize();
#ifdef __WXOSX__
        const char* mod = "⌘";
        const char* run = "⌘B  ·  ⌘R  ·  ⇧⌘R";
#else
        const char* mod = "Ctrl+";
        const char* run = "F9  ·  F10  ·  F11";
#endif
        const std::pair<wxString, wxString> rows[] = {
            {wxString(mod) + "N", "File baru"},
#ifdef __WXOSX__
            {wxString(mod) + "O", "Buka file atau folder"},
#else
            {wxString(mod) + "O", "Buka file"},
#endif
            {wxString(mod) + (wxString(mod) == "⌘" ? "⇧O" : "Shift+O"), "Buka folder proyek"},
            {run, "Compile  ·  Run  ·  Compile & Run"},
            {wxString(mod) + (wxString(mod) == "⌘" ? "⇧A" : "Shift+A"), "AI Agent Box"},
        };
        wxFont title = theme::UiFont(14).Bold();
        wxFont sub = theme::UiFont(1);
        wxFont body = theme::UiFont();
        int y = sz.y / 2 - FromDIP(120);
        dc.SetFont(title);
        dc.SetTextForeground(t.accent);
        wxSize ts = dc.GetTextExtent("turboIDE");
        dc.DrawText("turboIDE", (sz.x - ts.x) / 2, y);
        y += ts.y + FromDIP(4);
        dc.SetFont(sub);
        dc.SetTextForeground(t.subtext);
        wxString tag = "Buka, tulis, compile, jalan. Itu saja.";
        wxSize ss = dc.GetTextExtent(tag);
        dc.DrawText(tag, (sz.x - ss.x) / 2, y);
        y += ss.y + FromDIP(28);
        dc.SetFont(body);
        const int colW = FromDIP(170);
        for (const auto& r : rows) {
            dc.SetTextForeground(t.text);
            wxSize ks = dc.GetTextExtent(r.first);
            dc.DrawText(r.first, sz.x / 2 - FromDIP(12) - ks.x, y);
            dc.SetTextForeground(t.subtext);
            dc.DrawText(r.second, sz.x / 2 + FromDIP(12), y);
            y += ks.y + FromDIP(10);
            (void)colW;
        }
    }
};

namespace {

class FileDrop : public wxFileDropTarget {
public:
    explicit FileDrop(MainFrame* f) : m_frame(f) {}
    bool OnDropFiles(wxCoord, wxCoord, const wxArrayString& files) override {
        m_frame->OpenFiles(files);
        return true;
    }

private:
    MainFrame* m_frame;
};

#ifdef __WXOSX__
constexpr const char* kAccCompile = "\tCtrl+B";
constexpr const char* kAccRun = "\tCtrl+R";
constexpr const char* kAccCompileRun = "\tCtrl+Shift+R";
constexpr const char* kAccStop = "\tCtrl+.";
constexpr const char* kAccFindNext = "\tCtrl+G";
constexpr const char* kAccFindPrev = "\tCtrl+Shift+G";
constexpr const char* kAccReplace = "\tCtrl+Alt+F";
#else
constexpr const char* kAccCompile = "\tF9";
constexpr const char* kAccRun = "\tF10";
constexpr const char* kAccCompileRun = "\tF11";
constexpr const char* kAccStop = "\tCtrl+F2";
constexpr const char* kAccFindNext = "\tF3";
constexpr const char* kAccFindPrev = "\tShift+F3";
constexpr const char* kAccReplace = "\tCtrl+H";
#endif

const char* EolName(int eol) { return eol == wxSTC_EOL_CRLF ? "CRLF" : eol == wxSTC_EOL_CR ? "CR" : "LF"; }

// File di disk berbeda dari yang terakhir dibaca/disimpan tab ini (diubah program lain, Run, agent AI)?
bool ChangedOnDisk(const Document* d) {
    if (!d->loaded || d->path.empty() || !d->mtime.IsValid()) return false;
    const wxDateTime mt = FileMTime(d->path);
    return mt.IsValid() && (mt != d->mtime || FileSize(d->path) != d->diskSize);
}

}  // namespace

// --- konstruksi ---------------------------------------------------------------

MainFrame::MainFrame(const wxArrayString& files)
    : wxFrame(nullptr, wxID_ANY, "turboIDE", wxDefaultPosition, wxDefaultSize), m_history(10) {
    SetSize(FromDIP(wxSize(1240, 800)));
    SetMinSize(FromDIP(wxSize(640, 420)));
#ifndef __WXOSX__
    platform::SetWindowIcon(this);
#endif
    m_ps = ProjectSettings::Load(wxEmptyString);
    BuildMenus();
    BuildLayout();
    BindEvents();
    BindGitEvents();
    m_runner = std::make_unique<Runner>(m_output);
    m_tunnels = std::make_unique<SshTunnels>();
    ApplyTheme();
    wxPersistentRegisterAndRestore(this, "MainFrame");
    if (config::Bool("ui/flatten_layers", true)) platform::FlattenWindowLayers(this);
    RestoreSession();
    if (!files.empty()) OpenFiles(files);
    ShowEditorOrWelcome();
    UpdateTitle();
    UpdateStatus();
    RefreshGit();
    SyncMenuChecks();
    m_ramTimer.SetOwner(this);
    m_ramTimer.StartOnce(3000);  // ukur setelah jendela selesai digambar, lalu tiap 5 detik
    m_pollTimer.SetOwner(this);
    m_pollTimer.StartOnce(1000);
    shellenv::StartResolve();  // PATH login shell diambil di thread latar
}

MainFrame::~MainFrame() {
    m_history.Save(config::Get());
    config::Flush();
    m_aui.UnInit();
}

void MainFrame::BuildMenus() {
    auto* file = new wxMenu;
    file->Append(wxID_NEW, "&New\tCtrl+N");
#ifdef __WXOSX__
    file->Append(wxID_OPEN, "&Open… (file / folder)\tCtrl+O");
#else
    file->Append(wxID_OPEN, "&Open File…\tCtrl+O");
#endif
    file->Append(ID_OPEN_FOLDER, "Open &Folder…\tCtrl+Shift+O");
    m_recentMenu = new wxMenu;
    file->AppendSubMenu(m_recentMenu, "Open &Recent");
    file->AppendSeparator();
    file->Append(wxID_SAVE, "&Save\tCtrl+S");
    file->Append(wxID_SAVEAS, "Save &As…\tCtrl+Shift+S");
    file->Append(ID_SAVE_ALL, "Save A&ll\tCtrl+Alt+S");
    file->AppendSeparator();
    file->Append(ID_CLOSE_TAB, "&Close Tab\tCtrl+W");
    file->AppendSeparator();
    file->Append(wxID_PREFERENCES, "Settings…\tCtrl+,");
    file->AppendSeparator();
    file->Append(wxID_EXIT, "E&xit\tCtrl+Q");
    m_history.UseMenu(m_recentMenu);
    m_history.Load(config::Get());

    auto* edit = new wxMenu;
    edit->Append(wxID_UNDO, "&Undo\tCtrl+Z");
    edit->Append(wxID_REDO, "&Redo\tCtrl+Shift+Z");
    edit->AppendSeparator();
    edit->Append(wxID_CUT, "Cu&t\tCtrl+X");
    edit->Append(wxID_COPY, "&Copy\tCtrl+C");
    edit->Append(wxID_PASTE, "&Paste\tCtrl+V");
    edit->Append(wxID_SELECTALL, "Select &All\tCtrl+A");
    edit->AppendSeparator();
    edit->Append(ID_TOGGLE_COMMENT, "Toggle &Comment\tCtrl+/");
    edit->Append(ID_REINDENT, "Re-&indent\tCtrl+Shift+I");

    auto* search = new wxMenu;
    search->Append(ID_FIND, "&Find…\tCtrl+F");
    search->Append(ID_FIND_NEXT, wxString("Find &Next") + kAccFindNext);
    search->Append(ID_FIND_PREV, wxString("Find &Previous") + kAccFindPrev);
    search->Append(ID_REPLACE, wxString("&Replace…") + kAccReplace);
    search->AppendSeparator();
    search->Append(ID_GOTO, "&Go to Line…\tCtrl+L");

    auto* view = new wxMenu;
    view->Append(ID_THEME, "Tema &Dark / White\tCtrl+Alt+T");
    view->AppendSeparator();
    view->AppendCheckItem(ID_TOGGLE_TREE, "&Project Panel\tCtrl+Shift+E");
    view->AppendCheckItem(ID_TOGGLE_OUTPUT, "&Output Panel\tCtrl+J");
    view->AppendCheckItem(ID_TOGGLE_AI, "&AI Agent Box\tCtrl+Shift+A");
    view->AppendSeparator();
    view->Append(ID_NEXT_TAB, "Next Tab\tCtrl+PgDn");
    view->Append(ID_PREV_TAB, "Previous Tab\tCtrl+PgUp");

    auto* run = new wxMenu;
    run->Append(ID_COMPILE, wxString("&Compile / Cek") + kAccCompile);
    run->Append(ID_RUN, wxString("&Run") + kAccRun);
    run->Append(ID_COMPILE_RUN, wxString("Compile && R&un") + kAccCompileRun);
    run->Append(ID_STOP, wxString("&Stop") + kAccStop);
    run->AppendSeparator();
    run->Append(ID_RUN_SELECTION, "Jalankan Seleksi SQL\tCtrl+Enter");
    run->Append(ID_SERVE, "Serve PHP (php -S)\tShift+F10");
    run->AppendSeparator();
    auto* java = new wxMenu;
    java->AppendRadioItem(ID_JAVA_AUTO, "Auto-detect (Gradle / Maven / Ant / javac)");
    java->AppendRadioItem(ID_JAVA_JAVAC, "javac (file tunggal)");
    java->AppendRadioItem(ID_JAVA_ANT, "Apache Ant (build.xml)");
    java->AppendRadioItem(ID_JAVA_GRADLE, "Gradle (build.gradle)");
    java->AppendRadioItem(ID_JAVA_MAVEN, "Maven (pom.xml)");
    run->AppendSubMenu(java, "&Java Build Tool");
    run->Append(ID_FLUTTER_DEVICE, "&Flutter Device…");
    run->Append(ID_SQL_CONN, "Koneksi &Database…");

    auto* gitMenu = new wxMenu;
    gitMenu->Append(ID_GIT_INIT, "&Create Repository…");
    gitMenu->Append(ID_GIT_CLONE, "C&lone…");
    gitMenu->AppendSeparator();
    gitMenu->Append(ID_GIT_COMMIT, "&Commit…\tCtrl+K");
    gitMenu->Append(ID_GIT_PULL, "P&ull\tCtrl+T");
    gitMenu->Append(ID_GIT_PUSH, "&Push\tCtrl+Shift+K");
    gitMenu->AppendSeparator();
    gitMenu->Append(ID_GIT_BRANCH, "Switch &Branch…");
    gitMenu->Append(ID_GIT_HISTORY, "&History…");

    auto* ai = new wxMenu;
    ai->Append(ID_TOGGLE_AI, "Tampilkan / Sembunyikan AI Agent Box");
    ai->Append(ID_AI_LOGIN, "Login…");

    auto* help = new wxMenu;
    help->Append(wxID_ABOUT, "&About turboIDE");

    auto* bar = new wxMenuBar;
    bar->Append(file, "&File");
    bar->Append(edit, "&Edit");
    bar->Append(search, "&Search");
    bar->Append(view, "&View");
    bar->Append(run, "&Run");
    bar->Append(gitMenu, "&Git");
    bar->Append(ai, "&AI");
    bar->Append(help, "&Help");
    SetMenuBar(bar);

    // Shortcut tambahan di luar menu.
    std::vector<wxAcceleratorEntry> acc = {
        {wxACCEL_RAW_CTRL, WXK_TAB, ID_NEXT_TAB},
        {wxACCEL_RAW_CTRL | wxACCEL_SHIFT, WXK_TAB, ID_PREV_TAB},
#ifdef __WXOSX__
        {wxACCEL_NORMAL, WXK_F9, ID_COMPILE},
        {wxACCEL_NORMAL, WXK_F10, ID_RUN},
        {wxACCEL_NORMAL, WXK_F11, ID_COMPILE_RUN},
#else
        {wxACCEL_CTRL, 'B', ID_COMPILE},
        {wxACCEL_CTRL, 'R', ID_RUN},
#endif
    };
    SetAcceleratorTable(wxAcceleratorTable(static_cast<int>(acc.size()), acc.data()));
}

void MainFrame::BuildToolbar() {
#ifdef __WXOSX__
    const wxString c = "⌘B", r = "⌘R";
#else
    const wxString c = "F9", r = "F10";
#endif
    m_toolbar->AddTool(wxID_NEW, Icon::New, "", "File baru");
    m_toolbar->AddTool(wxID_OPEN, Icon::Open, "", "Buka file");
    m_toolbar->AddTool(wxID_SAVE, Icon::Save, "", "Simpan");
    m_toolbar->AddSeparator();
    m_toolbar->AddTool(ID_COMPILE, Icon::Compile, "Compile", "Compile / cek sintaks (" + c + ")", FlatToolBar::RoleAccent);
    m_toolbar->AddTool(ID_RUN, Icon::Run, "Run", "Jalankan (" + r + ")", FlatToolBar::RoleSuccess);
    m_toolbar->AddTool(ID_STOP, Icon::Stop, "Stop", "Hentikan proses", FlatToolBar::RoleError);
    m_toolbar->EnableTool(ID_STOP, false);
    m_toolbar->AddSeparator();
    m_toolbar->AddTool(ID_GIT_TOOLBAR, Icon::Git, "Git", "Git: commit, pull, push, branch, history");
    m_toolbar->AddStretch();
    m_toolbar->AddTool(ID_THEME, Icon::Theme, "", "Ganti tema Dark / White");
    m_toolbar->AddTool(ID_TOGGLE_AI, Icon::Ai, "AI", "AI Agent Box", FlatToolBar::RoleAccent);
}

void MainFrame::BuildLayout() {
    m_toolbar = new FlatToolBar(this);
    BuildToolbar();
    m_root = new wxPanel(this);
    m_status = new StatusBar(this);
    auto* outer = new wxBoxSizer(wxVERTICAL);
    outer->Add(m_toolbar, 0, wxEXPAND);
    outer->Add(m_root, 1, wxEXPAND);
    outer->Add(m_status, 0, wxEXPAND);
    SetSizer(outer);

    m_editorPane = new wxPanel(m_root);
    m_tabs = new TabBar(m_editorPane);
    m_editor = new EditorView(m_editorPane);
    m_editor->sqlFallback = m_ps.sqlDefault;
    m_welcome = new WelcomePanel(m_editorPane);
    auto* es = new wxBoxSizer(wxVERTICAL);
    es->Add(m_tabs, 0, wxEXPAND);
    es->Add(m_editor, 1, wxEXPAND);
    es->Add(m_welcome, 1, wxEXPAND);
    m_editorPane->SetSizer(es);

    m_tree = new ProjectTree(m_root);
    m_output = new OutputPanel(m_root);

    m_aui.SetManagedWindow(m_root);
    m_aui.SetFlags(wxAUI_MGR_LIVE_RESIZE);
    m_aui.AddPane(m_editorPane, wxAuiPaneInfo().Name("editor").CenterPane().PaneBorder(false));
    m_aui.AddPane(m_tree, wxAuiPaneInfo()
                              .Name("project").Caption("PROJECT").Left().Layer(0)
                              .BestSize(FromDIP(wxSize(static_cast<int>(config::Int("ui/tree_w", 240)), -1)))
                              .MinSize(FromDIP(wxSize(140, -1))).CloseButton(true).Floatable(false).Movable(false)
                              .PaneBorder(false).Show(config::Bool("ui/tree_shown", false)));
    m_aui.AddPane(m_output, wxAuiPaneInfo()
                                .Name("output").Caption("OUTPUT").Bottom().Layer(1)
                                .BestSize(FromDIP(wxSize(-1, static_cast<int>(config::Int("ui/output_h", 200)))))
                                .MinSize(FromDIP(wxSize(-1, 90))).CloseButton(true).Floatable(false).Movable(false)
                                .PaneBorder(false).Show(config::Bool("ui/output_shown", true)));
    m_aui.Update();

    m_tabs->SetDropTarget(new FileDrop(this));
    m_welcome->SetDropTarget(new FileDrop(this));
    m_tree->SetDropTarget(new FileDrop(this));
}

void MainFrame::BindEvents() {
    Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnClose, this);
    Bind(wxEVT_TIMER, [this](wxTimerEvent& e) {
        if (&e.GetTimer() == &m_ramTimer) {
            UpdateRam();
            if (!m_ramTimer.IsRunning()) m_ramTimer.Start(5000);
        } else if (&e.GetTimer() == &m_pollTimer) {
            PollDisk();
        } else if (&e.GetTimer() == &m_selfTestTimer) {
            // Median 3 sampel (2,5 s / 3,5 s / 4,5 s): kebal lonjakan sesaat saat jendela baru muncul.
            m_selfSamples.push_back(memstat::CurrentBytes() / 1048576.0);
            if (m_selfSamples.size() < 3) {
                m_selfTestTimer.StartOnce(1000);
                return;
            }
            if (!m_shotPath.empty()) {
                Update();
                bool shot = platform::SnapshotWindow(this, m_shotPath);
                wxPrintf("screenshot %s: %s\n", shot ? "OK" : "GAGAL", m_shotPath);
            }
            std::vector<double> v = m_selfSamples;
            std::sort(v.begin(), v.end());
            const double mb = v[1];
            const bool ok = mb <= m_selfTestLimit;
            wxPrintf("turboIDE RAM: %.1f MB (sampel %.1f / %.1f / %.1f, batas %ld MB) -> %s\n", mb, m_selfSamples[0],
                     m_selfSamples[1], m_selfSamples[2], m_selfTestLimit, ok ? "OK" : "GAGAL");
            fflush(stdout);
            SetAppExitCode(ok ? 0 : 1);
            Close(true);
        }
    });
    Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& e) {
        if (e.GetActive() && !m_closing) CallAfter([this] {
            m_tree->RefreshTree();
            CheckExternalChanges();
            RefreshGit();  // branch bisa diganti dari terminal / aplikasi lain
        });
        e.Skip();
    });

    // File
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { NewDocument(); }, wxID_NEW);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxString dir = Active() && !Active()->path.empty() ? wxFileName(Active()->path).GetPath() : m_projectDir;
        wxArrayString paths;
        // macOS: satu dialog untuk file maupun folder (folder → dibuka sebagai proyek).
        if (platform::ChooseFilesOrFolders(this, "Pilih file atau folder proyek", dir, &paths)) {
            if (!paths.empty()) OpenFiles(paths);
            return;
        }
        wxFileDialog fd(this, "Buka file", dir, wxEmptyString, wxFileSelectorDefaultWildcardStr,
                        wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);
        if (fd.ShowModal() != wxID_OK) return;
        fd.GetPaths(paths);
        OpenFiles(paths);
    }, wxID_OPEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxDirDialog dd(this, "Buka folder proyek", m_projectDir, wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
        if (dd.ShowModal() == wxID_OK) OpenFolder(dd.GetPath());
    }, ID_OPEN_FOLDER);
    Bind(wxEVT_MENU, [this](wxCommandEvent& e) {
        wxString f = m_history.GetHistoryFile(e.GetId() - wxID_FILE1);
        if (!OpenFile(f)) m_history.RemoveFileFromHistory(e.GetId() - wxID_FILE1);
    }, wxID_FILE1, wxID_FILE9);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Save(Active(), false); }, wxID_SAVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Save(Active(), true); }, wxID_SAVEAS);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { SaveAll(); }, ID_SAVE_ALL);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { if (m_active >= 0) CloseDoc(m_active); }, ID_CLOSE_TAB);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        SettingsResult r = ShowSettingsDialog(this);
        if (!r.accepted) return;
        if (r.themeChanged) SetDarkTheme(r.dark);
        else if (r.fontChanged) ApplyTheme();
    }, wxID_PREFERENCES);

    // Edit
    for (int id : {wxID_UNDO, wxID_REDO, wxID_CUT, wxID_COPY, wxID_PASTE, wxID_SELECTALL})
        Bind(wxEVT_MENU, &MainFrame::OnEditCommand, this, id);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        const Document* d = Active();
        if (d && !m_editor->ToggleComment())
            m_status->SetMessage(wxString(GetLang(d->lang).name) + " tidak mendukung komentar.", StatusBar::ToneError);
    }, ID_TOGGLE_COMMENT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (!Active()) return;
        m_editor->Reindent();
        m_status->SetMessage(m_editor->GetSelectionEmpty() ? "Re-indent seluruh file" : "Re-indent seleksi");
    }, ID_REINDENT);

    // Search
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ShowFind(false); }, ID_FIND);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ShowFind(true); }, ID_REPLACE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (m_findData.GetFindString().empty()) ShowFind(false);
        else FindText(m_findData.GetFindString(), m_findData.GetFlags() | wxFR_DOWN);
    }, ID_FIND_NEXT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (m_findData.GetFindString().empty()) ShowFind(false);
        else FindText(m_findData.GetFindString(), m_findData.GetFlags() & ~wxFR_DOWN);
    }, ID_FIND_PREV);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (!Active()) return;
        wxString s = wxGetTextFromUser("Baris (atau baris:kolom):", "Go to Line",
                                       wxString::Format("%d", m_editor->GetCurrentLine() + 1), this);
        long line = 0, col = 0;
        if (s.BeforeFirst(':').ToLong(&line) && line > 0) {
            s.AfterFirst(':').ToLong(&col);
            m_editor->GoToLine(static_cast<int>(line) - 1, col > 0 ? static_cast<int>(col) - 1 : 0);
            m_editor->SetFocus();
        }
    }, ID_GOTO);
    for (auto t : {wxEVT_FIND, wxEVT_FIND_NEXT, wxEVT_FIND_REPLACE, wxEVT_FIND_REPLACE_ALL, wxEVT_FIND_CLOSE})
        Bind(t, &MainFrame::OnFindEvent, this);

    // View
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { SetDarkTheme(!theme::IsDark()); }, ID_THEME);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { TogglePane(m_tree); }, ID_TOGGLE_TREE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { TogglePane(m_output); }, ID_TOGGLE_OUTPUT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ToggleAi(); }, ID_TOGGLE_AI);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (m_docs.size() > 1) Activate((m_active + 1) % static_cast<int>(m_docs.size()));
    }, ID_NEXT_TAB);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        int n = static_cast<int>(m_docs.size());
        if (n > 1) Activate((m_active + n - 1) % n);
    }, ID_PREV_TAB);

    // Run
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { DoBuild(BuildAction::Compile); }, ID_COMPILE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { DoBuild(BuildAction::Run); }, ID_RUN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { DoBuild(BuildAction::CompileRun); }, ID_COMPILE_RUN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        m_runner->Stop();
        m_tunnels->CancelOpening();
    }, ID_STOP);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { m_output->Clear(); }, ID_CLEAR_OUTPUT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { DoBuild(BuildAction::RunSelection); }, ID_RUN_SELECTION);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { DoBuild(BuildAction::Serve); }, ID_SERVE);
    Bind(wxEVT_MENU, [this](wxCommandEvent& e) { SetJavaTool(static_cast<JavaTool>(e.GetId() - ID_JAVA_AUTO)); },
         ID_JAVA_AUTO, ID_JAVA_MAVEN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxTextEntryDialog dlg(this,
                              "Device untuk 'flutter run' di proyek ini.\n"
                              "Kosong = desktop OS ini. Contoh: macos, windows, linux, chrome,\n"
                              "atau id emulator/HP dari perintah 'flutter devices'.",
                              "Flutter Device", m_ps.flutterDevice);
        if (dlg.ShowModal() != wxID_OK) return;
        m_ps.flutterDevice = dlg.GetValue().Strip(wxString::both);
        m_ps.Save();
        m_status->SetMessage("Flutter device: " + (m_ps.flutterDevice.empty() ? wxString("(desktop OS ini)") : m_ps.flutterDevice),
                             StatusBar::ToneOk);
    }, ID_FLUTTER_DEVICE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        LangId focus = Active() && IsSql(Active()->lang) ? Active()->lang : m_ps.sqlDefault;
        if (ShowSqlDialog(this, &m_ps, focus)) m_editor->sqlFallback = m_ps.sqlDefault;
    }, ID_SQL_CONN);

    // AI & Help
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (m_ai) {
            ShowPane(m_ai, true);
            m_ai->Login();
            return;
        }
        const LoginResult r = ShowLoginDialog(this, static_cast<AiProvider>(config::Int("ai/provider", 0) % 3));
        if (r != LoginResult::None) OpenAi(r == LoginResult::SignIn);
    }, ID_AI_LOGIN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxAboutDialogInfo info;
        info.SetName("turboIDE");
        info.SetVersion(TURBO_VERSION);
        info.SetDescription("IDE native yang ringan: tulis, compile, jalan.\n"
                            "Java · Python · PHP · MySQL · PostgreSQL · HTML · JS · Rust · Dart/Flutter\n"
                            "Shell · YAML · JSON · Markdown · Log\n"
                            "Git: create, clone, commit, pull, push, branch (git CLI)");
        info.SetCopyright("Komponen pihak ketiga: lihat THIRD_PARTY_NOTICES.txt");
        wxAboutBox(info, this);
    }, wxID_ABOUT);

    // Komponen
    m_tabs->onSelect = [this](int i) { Activate(i); };
    m_tabs->onClose = [this](int i) { CloseDoc(i); };
    m_tabs->onNew = [this] { NewDocument(); };
    m_tabs->onContext = [this](int i, const wxPoint& p) {
        wxMenu m;
        m.Append(ID_CLOSE_TAB, "Tutup");
        m.Append(ID_CLOSE_OTHERS, "Tutup yang lain");
        m.Append(ID_CLOSE_ALL, "Tutup semua");
        m.AppendSeparator();
        m.Append(ID_COPY_PATH, "Salin path");
        m.Enable(ID_COPY_PATH, !m_docs[i]->path.empty());
        int id = m_tabs->GetPopupMenuSelectionFromUser(m, p);
        if (id == ID_CLOSE_TAB) {
            CloseDoc(i);
        } else if (id == ID_CLOSE_OTHERS || id == ID_CLOSE_ALL) {
            Document* keep = id == ID_CLOSE_OTHERS ? m_docs[i].get() : nullptr;
            for (int k = static_cast<int>(m_docs.size()) - 1; k >= 0; --k)
                if (m_docs[k].get() != keep && !CloseDoc(k)) break;
        } else if (id == ID_COPY_PATH && wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(m_docs[i]->path));
            wxTheClipboard->Close();
        }
    };
    m_editor->onUiUpdate = [this] { UpdateStatus(); };
    m_editor->onModifiedChanged = [this](Document* d) {
        UpdateTab(d);
        UpdateTitle();
    };
    m_tree->onOpen = [this](const wxString& p) { OpenFile(p); };
    m_tree->onRenamed = [this](const wxString& from, const wxString& to) {
        for (auto& d : m_docs)
            if (d->path == from) {
                d->path = to;
                UpdateTab(d.get());
            }
        UpdateTitle();
    };
    m_tree->onDeleted = [this](const wxString& path) {
        for (auto& d : m_docs)
            if (d->path == path || d->path.StartsWith(path + wxFileName::GetPathSeparator())) d->mtime = wxDateTime();
    };
    m_output->onInput = [this](const wxString& s) {
        if (m_runner->Running()) m_runner->SendInput(s);
        else m_output->Info("Tidak ada program yang sedang berjalan.");
    };
    m_output->onEof = [this] { m_runner->SendEof(); };
    m_output->onStop = [this] { m_runner->Stop(); };
    m_output->onJump = [this](const ErrorLoc& loc) { JumpTo(loc); };
    m_status->onClick = [this](StatusBar::Field f, const wxPoint& p) { OnStatusClick(f, p); };
    m_aui.Bind(wxEVT_AUI_PANE_CLOSE, [this](wxAuiManagerEvent& e) {
        if (m_ai && e.GetPane()->window == m_ai) {
            e.Veto();
            CallAfter([this] {
                if (m_ai && m_ai->ConfirmStop("Hentikan dan tutup?")) DestroyAiPanel();
            });
        } else {
            CallAfter([this] { SyncMenuChecks(); });
        }
    });
}

// --- tema & panel -----------------------------------------------------------

void MainFrame::SetDarkTheme(bool dark) {
    theme::SetDark(dark);
    config::Set("ui/theme", dark ? "dark" : "light");
#if wxCHECK_VERSION(3, 3, 0)
    if (wxTheApp->SetAppearance(dark ? wxApp::Appearance::Dark : wxApp::Appearance::Light) ==
        wxApp::AppearanceResult::CannotChange)
        m_status->SetMessage("Menu & dialog bawaan OS ikut tema baru setelah restart.");
#endif
    ApplyTheme();
}

void MainFrame::ApplyTheme() {
    const Theme& t = theme::Current();
    SetBackgroundColour(t.chrome);
    m_root->SetBackgroundColour(t.chrome);
    m_editorPane->SetBackgroundColour(t.bg);
    m_toolbar->ApplyTheme();
    m_tabs->ApplyTheme();
    if (m_historyWin) m_historyWin->ApplyTheme();
    m_status->ApplyTheme();
    m_tree->ApplyTheme();
    m_output->ApplyTheme();
    m_editor->ApplyTheme();
    m_welcome->Refresh();
    if (m_ai) m_ai->ApplyTheme();
    wxAuiDockArt* art = m_aui.GetArtProvider();
    art->SetMetric(wxAUI_DOCKART_GRADIENT_TYPE, wxAUI_GRADIENT_NONE);
    art->SetMetric(wxAUI_DOCKART_SASH_SIZE, FromDIP(4));
    art->SetMetric(wxAUI_DOCKART_CAPTION_SIZE, FromDIP(24));
    art->SetMetric(wxAUI_DOCKART_PANE_BORDER_SIZE, 0);
    art->SetColour(wxAUI_DOCKART_BACKGROUND_COLOUR, t.chrome);
    art->SetColour(wxAUI_DOCKART_SASH_COLOUR, t.chrome);
    art->SetColour(wxAUI_DOCKART_BORDER_COLOUR, t.border);
    art->SetColour(wxAUI_DOCKART_GRIPPER_COLOUR, t.border);
    for (int id : {wxAUI_DOCKART_ACTIVE_CAPTION_COLOUR, wxAUI_DOCKART_ACTIVE_CAPTION_GRADIENT_COLOUR,
                   wxAUI_DOCKART_INACTIVE_CAPTION_COLOUR, wxAUI_DOCKART_INACTIVE_CAPTION_GRADIENT_COLOUR})
        art->SetColour(id, t.panel);
    art->SetColour(wxAUI_DOCKART_ACTIVE_CAPTION_TEXT_COLOUR, t.subtext);
    art->SetColour(wxAUI_DOCKART_INACTIVE_CAPTION_TEXT_COLOUR, t.subtext);
    art->SetFont(wxAUI_DOCKART_CAPTION_FONT, theme::UiFont(-1).Bold());
    m_aui.Update();
    Refresh();
}

void MainFrame::ShowEditorOrWelcome() {
    const bool any = !m_docs.empty();
    m_editorPane->Freeze();
    m_editor->Show(any);
    m_tabs->Show(any);
    m_welcome->Show(!any);
    m_editorPane->Layout();
    m_editorPane->Thaw();
}

void MainFrame::ShowPane(wxWindow* w, bool show) {
    wxAuiPaneInfo& p = m_aui.GetPane(w);
    if (!p.IsOk() || p.IsShown() == show) return;
    if (!show) p.BestSize(w->GetSize());  // dibuka lagi dengan ukuran yang sama
    p.Show(show);
    m_aui.Update();
    SyncMenuChecks();
}

void MainFrame::TogglePane(wxWindow* w) { ShowPane(w, !m_aui.GetPane(w).IsShown()); }

void MainFrame::ToggleAi() {
    if (!m_ai) {
        OpenAi();
    } else if (!m_aui.GetPane(m_ai).IsShown()) {
        ShowPane(m_ai, true);
        m_ai->FocusInput();
    } else if (m_ai->HasSession()) {
        ShowPane(m_ai, false);
        m_editor->SetFocus();
    } else {
        DestroyAiPanel();
    }
}

void MainFrame::OpenAi(bool signIn) {
    const int min = FromDIP(280);
    const int width = std::min(FromDIP(static_cast<int>(config::Int("ui/ai_width", 520))), GetClientSize().x * 45 / 100);
    m_ai = new AiPanel(m_root, this, signIn);
    m_aui.AddPane(m_ai, wxAuiPaneInfo()
                            .Name("ai").Caption("AI AGENT").Right().Layer(2)
                            .BestSize(std::max(min, width), -1).MinSize(min, -1)
                            .CloseButton(true).Floatable(false).Movable(false).PaneBorder(false));
    m_aui.Update();
    m_ai->FocusInput();
    SyncMenuChecks();
}

void MainFrame::DestroyAiPanel() {
    if (!m_ai) return;
    config::SetInt("ui/ai_width", ToDIP(m_ai->GetSize()).x);
    m_aui.DetachPane(m_ai);
    m_ai->Destroy();  // AI box ditutup = memorinya dilepas, bukan disembunyikan
    m_ai = nullptr;
    m_aui.Update();
    if (!m_closing) m_editor->SetFocus();
    SyncMenuChecks();
}

void MainFrame::SyncMenuChecks() {
    wxMenuBar* mb = GetMenuBar();
    if (!mb) return;
    mb->Check(ID_TOGGLE_TREE, m_aui.GetPane(m_tree).IsShown());
    mb->Check(ID_TOGGLE_OUTPUT, m_aui.GetPane(m_output).IsShown());
    mb->Check(ID_TOGGLE_AI, m_ai && m_aui.GetPane(m_ai).IsShown());
    mb->Check(ID_JAVA_AUTO + static_cast<int>(m_ps.javaTool), true);
}

// --- dokumen ------------------------------------------------------------------

Document* MainFrame::Active() const {
    return m_active >= 0 && m_active < static_cast<int>(m_docs.size()) ? m_docs[m_active].get() : nullptr;
}

int MainFrame::IndexOf(const Document* d) const {
    for (size_t i = 0; i < m_docs.size(); ++i)
        if (m_docs[i].get() == d) return static_cast<int>(i);
    return -1;
}

Document* MainFrame::NewDocument() {
    auto d = std::make_unique<Document>();
    d->untitledName = wxString::Format("untitled-%d", ++m_untitled);
    d->loaded = true;
#ifdef __WXMSW__
    d->eol = wxSTC_EOL_CRLF;
#else
    d->eol = wxSTC_EOL_LF;
#endif
    Document* p = d.get();
    m_docs.push_back(std::move(d));
    m_tabs->Add(p->Name(), p->Name());
    Activate(static_cast<int>(m_docs.size()) - 1);
    return p;
}

void MainFrame::OpenFiles(const wxArrayString& files) {
    for (const wxString& f : files) OpenFile(f);
    Raise();
}

bool MainFrame::OpenFile(const wxString& pathIn, int line, int col) {
    wxFileName fn(pathIn);
    fn.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE | wxPATH_NORM_TILDE);
    const wxString path = fn.GetFullPath();
    if (wxDirExists(path)) {
        OpenFolder(path);
        return true;
    }
    for (size_t i = 0; i < m_docs.size(); ++i)
        if (m_docs[i]->path == path) {
            Activate(static_cast<int>(i));
            if (line > 0) m_editor->GoToLine(line - 1, col > 0 ? col - 1 : 0);
            return true;
        }
    if (!wxFileName::FileExists(path)) {
        m_status->SetMessage("File tidak ditemukan: " + path, StatusBar::ToneError);
        return false;
    }
    // Tab "untitled" kosong yang belum disentuh diganti saja.
    if (m_docs.size() == 1 && m_docs[0]->path.empty() && !m_docs[0]->modified && m_editor->GetLength() == 0) {
        m_editor->FreeSciDoc(m_docs[0].get());
        m_docs.clear();
        m_tabs->Remove(0);
        m_active = -1;
    }
    auto d = std::make_unique<Document>();
    d->path = path;
    Document* p = d.get();
    m_docs.push_back(std::move(d));
    const int idx = static_cast<int>(m_docs.size()) - 1;
    m_tabs->Add(p->Name(), path);
    wxString err;
    bool ok = m_editor->Load(p, &err);
    if (!ok && err == EditorView::kBinaryError) {
        if (wxMessageBox("'" + p->Name() + "' tampaknya file biner. Tetap buka sebagai teks?", "turboIDE",
                         wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) == wxYES)
            ok = m_editor->Load(p, &err, true);
        else
            err = "dibatalkan";
    }
    if (!ok) {
        m_editor->FreeSciDoc(p);
        m_docs.pop_back();
        m_tabs->Remove(idx);
        if (Active()) m_editor->ShowDoc(Active());
        m_status->SetMessage("Gagal membuka " + path + ": " + err, StatusBar::ToneError);
        ShowEditorOrWelcome();
        return false;
    }
    m_active = idx;
    m_tabs->SetActive(idx);
    if (line > 0) m_editor->GoToLine(line - 1, col > 0 ? col - 1 : 0);
    m_history.AddFileToHistory(path);
    UpdateTab(p);
    ShowEditorOrWelcome();
    UpdateTitle();
    UpdateStatus();
    m_status->ClearTransient();
    if (p->large) m_status->SetMessage("File besar: highlight & folding dimatikan supaya tetap ringan.");
    if (m_ai) m_ai->UpdateAttachLabels();
    m_editor->SetFocus();
    return true;
}

void MainFrame::OpenFolder(const wxString& dirIn) {
    wxFileName fn = wxFileName::DirName(dirIn);
    fn.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE | wxPATH_NORM_TILDE);
    m_projectDir = fn.GetPath();
    m_ps = ProjectSettings::Load(m_projectDir);
    m_editor->sqlFallback = m_ps.sqlDefault;
    m_tree->SetRoot(m_projectDir);
    ShowPane(m_tree, true);
    config::Set("session/project", m_projectDir);
    UpdateTitle();
    RefreshGit();
    SyncMenuChecks();
}

void MainFrame::Activate(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_docs.size())) return;
    Document* d = m_docs[idx].get();
    m_active = idx;
    m_tabs->SetActive(idx);
    m_status->ClearTransient();  // pesan lama (mis. "Tidak ada file yang aktif") tak relevan lagi
    if (!d->loaded && !d->path.empty()) {
        wxString err;
        if (!m_editor->Load(d, &err)) {
            const wxString failed = "Gagal membuka " + d->path + ": " + err;
            m_editor->FreeSciDoc(d);
            m_docs.erase(m_docs.begin() + idx);
            m_tabs->Remove(idx);
            m_active = -1;
            if (!m_docs.empty()) Activate(std::min(idx, static_cast<int>(m_docs.size()) - 1));
            ShowEditorOrWelcome();
            m_status->SetMessage(failed, StatusBar::ToneError);  // terakhir: Activate() menghapus pesan
            return;
        }
        UpdateTab(d);
    } else {
        m_editor->ShowDoc(d);
        if (!d->modified && ChangedOnDisk(d)) Reload(d);
    }
    ShowEditorOrWelcome();
    UpdateTitle();
    UpdateStatus();
    RefreshGit();
    if (m_ai) m_ai->UpdateAttachLabels();
    m_editor->SetFocus();
}

bool MainFrame::ConfirmSave(Document* d) {
    wxMessageDialog dlg(this, "Simpan perubahan pada '" + d->Name() + "'?", "turboIDE",
                        wxYES_NO | wxCANCEL | wxICON_QUESTION);
    dlg.SetYesNoCancelLabels("Simpan", "Jangan simpan", "Batal");
    switch (dlg.ShowModal()) {
        case wxID_YES: return Save(d, false);
        case wxID_NO: return true;
        default: return false;
    }
}

bool MainFrame::CloseDoc(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_docs.size())) return false;
    Document* d = m_docs[idx].get();
    if (d->modified) {
        Activate(idx);
        if (!ConfirmSave(d)) return false;
    }
    const bool wasActive = idx == m_active;
    m_editor->FreeSciDoc(d);
    m_docs.erase(m_docs.begin() + idx);
    m_tabs->Remove(idx);
    if (m_docs.empty()) {
        m_active = -1;
        m_editor->ShowDoc(nullptr);
    } else if (wasActive) {
        m_active = -1;
        Activate(std::min(idx, static_cast<int>(m_docs.size()) - 1));
    } else {
        if (m_active > idx) --m_active;
        m_tabs->SetActive(m_active);
    }
    ShowEditorOrWelcome();
    RefreshGit();
    UpdateTitle();
    UpdateStatus();
    if (m_ai) m_ai->UpdateAttachLabels();
    return true;
}

std::string MainFrame::DocHead(Document* d) {
    if (d != Active()) return {};
    return m_editor->RawText(0, std::min(m_editor->GetLength(), 65536));
}

bool MainFrame::Save(Document* d, bool saveAs) {
    if (!d) return false;
    wxString path = d->path;
    const bool fresh = path.empty() || saveAs;
    if (fresh) {
        wxString dir = path.empty() ? m_projectDir : wxFileName(path).GetPath();
        wxFileDialog fd(this, "Simpan sebagai", dir, path.empty() ? d->Name() : wxFileName(path).GetFullName(),
                        wxFileSelectorDefaultWildcardStr, wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (fd.ShowModal() != wxID_OK) return false;
        path = fd.GetPath();
    }
    // File berubah di disk sejak dibuka/disimpan (program lain, Run, agent AI)? Tanya dulu.
    if (!fresh && ChangedOnDisk(d)) {
        wxMessageDialog ask(this,
                            "'" + d->Name() + "' sudah diubah oleh program lain sejak dibuka.\n\n"
                            "Timpa: simpan isi editor (perubahan dari luar hilang).\n"
                            "Muat ulang: pakai isi di disk (editan yang belum disimpan hilang).",
                            "turboIDE", wxYES_NO | wxCANCEL | wxCANCEL_DEFAULT | wxICON_WARNING);
        ask.SetYesNoCancelLabels("Timpa", "Muat ulang", "Batal");
        const int r = ask.ShowModal();
        if (r == wxID_CANCEL) return false;
        if (r == wxID_NO) {
            Reload(d);
            UpdateTitle();
            return false;
        }
    }
    wxString err;
    if (!m_editor->Save(d, path, &err)) {
        wxMessageBox("Gagal menyimpan " + path + ":\n" + err, "turboIDE", wxICON_ERROR, this);
        return false;
    }
    if (fresh) {
        std::string head = DocHead(d);
        LangId lang = DetectLang(path, head.data(), head.size(), m_ps.sqlDefault);
        if (lang != d->lang) m_editor->SetLanguage(d, lang);
        if (!m_projectDir.empty() && path.StartsWith(m_projectDir)) m_tree->RefreshTree();
    }
    m_history.AddFileToHistory(path);
    UpdateTab(d);
    UpdateTitle();
    UpdateStatus();
    m_status->SetMessage("Tersimpan: " + d->Name(), StatusBar::ToneOk);
    return true;
}

bool MainFrame::SaveAll() {
    for (auto& d : m_docs)
        if (d->loaded && d->modified && !Save(d.get(), false)) return false;
    return true;
}

void MainFrame::UpdateTab(Document* d) {
    int i = IndexOf(d);
    if (i < 0) return;
    m_tabs->SetTitle(i, d->Name(), d->path.empty() ? d->Name() : d->path);
    m_tabs->SetModified(i, d->modified);
}

void MainFrame::UpdateTitle() {
    Document* d = Active();
    wxString t;
    if (d) t = (d->modified ? "• " : "") + d->Name() + " — ";
    if (!m_projectDir.empty()) t += wxFileName::DirName(m_projectDir).GetDirs().Last() + " — ";
    SetTitle(t + "turboIDE");
#ifdef __WXOSX__
    OSXSetModified(d && d->modified);
#endif
}

void MainFrame::UpdateStatus() {
    Document* d = Active();
    if (!d) {
        for (int f : {StatusBar::Pos, StatusBar::Encoding, StatusBar::Eol, StatusBar::Indent, StatusBar::Lang})
            m_status->SetText(static_cast<StatusBar::Field>(f), wxEmptyString);
        return;
    }
    const int pos = m_editor->GetCurrentPos();
    const int line = m_editor->LineFromPosition(pos);
    wxString where = wxString::Format("Ln %d, Col %d", line + 1, m_editor->GetColumn(pos) + 1);
    const int selLen = m_editor->GetSelectionEnd() - m_editor->GetSelectionStart();
    if (selLen > 0) where += wxString::Format(" (%d dipilih)", selLen);
    m_status->SetText(StatusBar::Pos, where);
    m_status->SetText(StatusBar::Encoding, EncodingName(d->enc));
    m_status->SetText(StatusBar::Eol, EolName(d->eol));
    const bool mixed = d->useTabs && d->tabWidth > 0 && d->tabWidth != d->indent;
    m_status->SetText(StatusBar::Indent, mixed ? wxString::Format("Tab: %d, indent: %d", d->tabWidth, d->indent)
                                         : d->useTabs ? wxString::Format("Tab: %d", d->indent)
                                                      : wxString::Format("Spasi: %d", d->indent));
    m_status->SetText(StatusBar::Lang, GetLang(d->lang).name);
}

void MainFrame::SampleRam() {
    const size_t now = memstat::CurrentBytes();
    if (!m_ramLow || now < m_ramLow) m_ramLow = now;
}

void MainFrame::UpdateRam() {
    SampleRam();
    m_status->SetText(StatusBar::Ram, wxString::Format("RAM %.0f MB", m_ramLow / 1048576.0));
    m_ramLow = 0;
}

void MainFrame::OnStatusClick(int field, const wxPoint& screenPos) {
    if (field == StatusBar::Branch) {
        OnGitBranch();
        return;
    }
    Document* d = Active();
    if (!d) return;
    wxMenu m;
    const wxPoint p = m_status->ScreenToClient(screenPos);
    int base = wxID_HIGHEST + 900;
    if (field == StatusBar::Encoding) {
        const Encoding encs[] = {Encoding::Utf8, Encoding::Utf8Bom, Encoding::Utf16LE, Encoding::Utf16BE, Encoding::Latin1};
        for (int i = 0; i < 5; ++i) m.AppendRadioItem(base + i, EncodingName(encs[i]))->Check(d->enc == encs[i]);
        int id = m_status->GetPopupMenuSelectionFromUser(m, p);
        if (id >= base && id < base + 5 && d->enc != encs[id - base]) {
            d->enc = encs[id - base];
            m_status->SetMessage(wxString("Encoding ") + EncodingName(d->enc) + " dipakai saat menyimpan.");
        }
    } else if (field == StatusBar::Eol) {
        const int eols[] = {wxSTC_EOL_LF, wxSTC_EOL_CRLF, wxSTC_EOL_CR};
        for (int i = 0; i < 3; ++i) m.AppendRadioItem(base + i, EolName(eols[i]))->Check(d->eol == eols[i]);
        int id = m_status->GetPopupMenuSelectionFromUser(m, p);
        if (id >= base && id < base + 3) m_editor->SetEolMode(d, eols[id - base]);
    } else if (field == StatusBar::Indent) {
        const int widths[] = {2, 4, 8};
        for (int i = 0; i < 3; ++i)
            m.AppendRadioItem(base + i, wxString::Format("Spasi: %d", widths[i]))->Check(!d->useTabs && d->indent == widths[i]);
        m.AppendRadioItem(base + 3, "Tab")->Check(d->useTabs);
        m.AppendSeparator();
        m.Append(base + 4, "Konversi indentasi file ke pengaturan ini");
        int id = m_status->GetPopupMenuSelectionFromUser(m, p);
        if (id >= base && id < base + 3) m_editor->SetIndentStyle(d, false, widths[id - base], false);
        else if (id == base + 3) m_editor->SetIndentStyle(d, true, d->indent, false);
        else if (id == base + 4) m_editor->SetIndentStyle(d, d->useTabs, d->indent, true);
    } else if (field == StatusBar::Lang) {
        const auto& langs = AllLangs();
        for (size_t i = 0; i < langs.size(); ++i)
            m.AppendRadioItem(base + static_cast<int>(i), GetLang(langs[i]).name)->Check(d->lang == langs[i]);
        int id = m_status->GetPopupMenuSelectionFromUser(m, p);
        if (id >= base && id < base + static_cast<int>(langs.size())) m_editor->SetLanguage(d, langs[id - base]);
    }
    UpdateStatus();
}

void MainFrame::OnEditCommand(wxCommandEvent& e) {
    wxWindow* w = wxWindow::FindFocus();
    if (auto* term = dynamic_cast<TermView*>(w)) {
        term->Edit(e.GetId());
        return;
    }
    wxStyledTextCtrl* stc = dynamic_cast<wxStyledTextCtrl*>(w);
    wxTextEntry* te = stc ? nullptr : dynamic_cast<wxTextEntry*>(w);
    if (!stc && !te) stc = m_docs.empty() ? nullptr : m_editor;
    const int id = e.GetId();
    if (stc) {
        switch (id) {
            case wxID_UNDO: stc->Undo(); break;
            case wxID_REDO: stc->Redo(); break;
            case wxID_CUT: stc->Cut(); break;
            case wxID_COPY: stc->Copy(); break;
            case wxID_PASTE: stc->Paste(); break;
            case wxID_SELECTALL: stc->SelectAll(); break;
        }
    } else if (te) {
        switch (id) {
            case wxID_UNDO: te->Undo(); break;
            case wxID_REDO: te->Redo(); break;
            case wxID_CUT: te->Cut(); break;
            case wxID_COPY: te->Copy(); break;
            case wxID_PASTE: te->Paste(); break;
            case wxID_SELECTALL: te->SelectAll(); break;
        }
    }
}

bool MainFrame::Reload(Document* d) {
    Document* cur = Active();
    wxString err;
    m_editor->Freeze();
    const bool ok = m_editor->Load(d, &err);
    if (cur && cur != d) m_editor->ShowDoc(cur);
    m_editor->Thaw();
    d->reloadFailed = !ok;
    if (!ok) m_status->SetMessage("Gagal memuat ulang " + d->Name() + ": " + err, StatusBar::ToneError);
    UpdateTab(d);
    return ok;
}

void MainFrame::CheckExternalChanges() {
    if (m_checkingFiles) return;
    m_checkingFiles = true;
    for (auto& up : m_docs) {
        Document* d = up.get();
        if (!d->modified && d != Active()) continue;  // tab latar dimuat ulang saat dibuka (Activate)
        if (!ChangedOnDisk(d)) continue;
        if (!d->modified || wxMessageBox("'" + d->Name() + "' berubah di disk (oleh program lain / agent AI).\n"
                                         "Muat ulang dan buang perubahan yang belum disimpan?",
                                         "turboIDE", wxYES_NO | wxICON_QUESTION, this) == wxYES) {
            Reload(d);
        } else {
            d->mtime = FileMTime(d->path);  // user memilih tetap: jangan tanya lagi untuk versi disk yang sama
            d->diskSize = FileSize(d->path);
        }
    }
    m_checkingFiles = false;
    UpdateTitle();
    UpdateStatus();
}

void MainFrame::PollDisk() {
    if (m_closing) return;
#ifdef __WXOSX__
    // Selama jendela digambar macOS memakai ±85 MB tambahan (GPU dan buffer kedua) dan melepasnya <1 detik kemudian.
    // Label RAM menampilkan angka terkecil sejak tampilan terakhir: pemakaian yang menetap, bukan lonjakan itu.
    SampleRam();
#endif
    wxStopWatch took;
    if (!IsIconized()) {
        if (m_tree->IsShownOnScreen()) m_tree->Poll();
        Document* d = Active();
        // File yang baru saja ditulis ditunggu tenang dulu (1 detik) supaya tidak terbaca setengah jadi,
        // kecuali log: bisa ditulis tanpa henti, dan yang belum lengkap hanya baris terakhirnya.
        // Tab dengan editan tidak disentuh: ditanyakan saat jendela diaktifkan atau disimpan.
        if (d && !d->modified && !d->reloadFailed && !m_checkingFiles && ChangedOnDisk(d) &&
            ((d->lang == LangId::Log && !d->large) ||
             wxDateTime::UNow().Subtract(FileMTime(d->path)).Abs() >= wxTimeSpan::Second()))
            Reload(d);
        RefreshGit();  // branch bisa diganti dari terminal di AI box
    }
    // Disk lambat (drive jaringan): jedanya melar, jadi pengecekan memakan paling banyak ±5% waktu.
    m_pollTimer.StartOnce(static_cast<int>(std::min(600000L, std::max(1000L, took.Time() * 20))));
}

// --- sesi ---------------------------------------------------------------------

void MainFrame::SaveSession() {
    wxConfigBase& c = config::Get();
    c.DeleteGroup("/session");
    int n = 0, active = 0;
    for (size_t i = 0; i < m_docs.size(); ++i) {
        Document* d = m_docs[i].get();
        if (d->path.empty()) continue;
        if (static_cast<int>(i) == m_active) active = n;
        int line = -1;
        if (d == Active()) line = m_editor->GetCurrentLine();
        else if (!d->loaded) line = d->pendingLine;
        c.Write(wxString::Format("/session/file%d", n), d->path);
        c.Write(wxString::Format("/session/line%d", n), line);
        ++n;
    }
    c.Write("/session/count", n);
    c.Write("/session/active", active);
    c.Write("/session/project", m_projectDir);
    c.Write("/ui/tree_shown", m_aui.GetPane(m_tree).IsShown());
    c.Write("/ui/output_shown", m_aui.GetPane(m_output).IsShown());
    if (m_aui.GetPane(m_tree).IsShown()) c.Write("/ui/tree_w", ToDIP(m_tree->GetSize()).x);
    if (m_aui.GetPane(m_output).IsShown()) c.Write("/ui/output_h", ToDIP(m_output->GetSize()).y);
    m_history.Save(c);
    c.Flush();
}

void MainFrame::RestoreSession() {
    wxString project = config::Str("session/project");
    if (!project.empty() && wxDirExists(project)) OpenFolder(project);
    long n = config::Int("session/count", 0);
    for (long i = 0; i < n && i < 50; ++i) {
        wxString path = config::Str(wxString::Format("session/file%ld", i));
        if (path.empty() || !wxFileName::FileExists(path)) continue;
        auto d = std::make_unique<Document>();
        d->path = path;
        d->lang = DetectLang(path, nullptr, 0, m_ps.sqlDefault);
        d->pendingLine = static_cast<int>(config::Int(wxString::Format("session/line%ld", i), -1));
        d->loaded = false;  // dibaca dari disk saat tab pertama kali dibuka
        m_tabs->Add(d->Name(), path);
        m_docs.push_back(std::move(d));
    }
    if (!m_docs.empty()) Activate(std::min<int>(static_cast<int>(config::Int("session/active", 0)),
                                                 static_cast<int>(m_docs.size()) - 1));
}

void MainFrame::OnClose(wxCloseEvent& e) {
    if (m_runner->Running()) {
        if (e.CanVeto() && wxMessageBox("Program masih berjalan. Hentikan dan keluar?", "turboIDE",
                                        wxYES_NO | wxICON_QUESTION, this) != wxYES) {
            e.Veto();
            return;
        }
        m_runner->Stop();
    }
    if (e.CanVeto() && m_selfTestLimit == 0) {
        if (m_ai && !m_ai->ConfirmStop("Hentikan dan keluar?")) {
            e.Veto();
            return;
        }
        for (size_t i = 0; i < m_docs.size(); ++i)
            if (m_docs[i]->modified) {
                Activate(static_cast<int>(i));
                if (!ConfirmSave(m_docs[i].get())) {
                    e.Veto();
                    return;
                }
            }
    }
    m_closing = true;
    if (m_selfTestLimit == 0) SaveSession();
    if (m_findDlg) m_findDlg->Destroy();
    DestroyAiPanel();
    for (auto& d : m_docs) m_editor->FreeSciDoc(d.get());
    m_docs.clear();
    Destroy();
}

// --- find / replace -----------------------------------------------------------

void MainFrame::ShowFind(bool replace) {
    if (!Active()) return;
    wxString sel = m_editor->GetSelectedText();
    if (!sel.empty() && !sel.Contains("\n")) m_findData.SetFindString(sel);
    if (m_findDlg) {
        const bool isReplace = m_findDlg->HasFlag(wxFR_REPLACEDIALOG);
        if (isReplace == replace) {
            m_findDlg->Raise();
            return;
        }
        m_findDlg->Destroy();
    }
    if (!(m_findData.GetFlags() & wxFR_DOWN)) m_findData.SetFlags(m_findData.GetFlags() | wxFR_DOWN);
    m_findDlg = new wxFindReplaceDialog(this, &m_findData, replace ? "Replace" : "Find", replace ? wxFR_REPLACEDIALOG : 0);
    m_findDlg->Show();
}

bool MainFrame::FindText(const wxString& what, int flags, bool quiet) {
    if (!Active() || what.empty()) return false;
    int sci = 0;
    if (flags & wxFR_MATCHCASE) sci |= wxSTC_FIND_MATCHCASE;
    if (flags & wxFR_WHOLEWORD) sci |= wxSTC_FIND_WHOLEWORD;
    const bool down = flags & wxFR_DOWN;
    m_editor->SetSearchFlags(sci);
    const int start = down ? m_editor->GetSelectionEnd() : m_editor->GetSelectionStart();
    m_editor->SetTargetRange(start, down ? m_editor->GetLength() : 0);
    int pos = m_editor->SearchInTarget(what);
    if (pos < 0) {  // ulang dari awal/akhir dokumen
        m_editor->SetTargetRange(down ? 0 : m_editor->GetLength(), start);
        pos = m_editor->SearchInTarget(what);
    }
    if (pos < 0) {
        if (!quiet) m_status->SetMessage("Tidak ditemukan: " + what, StatusBar::ToneError);
        return false;
    }
    m_editor->SetSelection(m_editor->GetTargetStart(), m_editor->GetTargetEnd());
    m_editor->EnsureCaretVisible();
    m_status->SetMessage(wxEmptyString);
    return true;
}

void MainFrame::OnFindEvent(wxFindDialogEvent& e) {
    const wxEventType t = e.GetEventType();
    if (t == wxEVT_FIND_CLOSE) {
        if (m_findDlg) m_findDlg->Destroy();
        m_findDlg = nullptr;
        return;
    }
    if (!Active()) return;
    const wxString what = e.GetFindString();
    const int flags = e.GetFlags();
    if (what.empty()) return;
    if (t == wxEVT_FIND || t == wxEVT_FIND_NEXT) {
        FindText(what, flags);
    } else if (t == wxEVT_FIND_REPLACE) {
        wxString sel = m_editor->GetSelectedText();
        bool match = (flags & wxFR_MATCHCASE) ? sel == what : sel.IsSameAs(what, false);
        if (match) m_editor->ReplaceSelection(e.GetReplaceString());
        FindText(what, flags | wxFR_DOWN);
    } else if (t == wxEVT_FIND_REPLACE_ALL) {
        int sci = 0;
        if (flags & wxFR_MATCHCASE) sci |= wxSTC_FIND_MATCHCASE;
        if (flags & wxFR_WHOLEWORD) sci |= wxSTC_FIND_WHOLEWORD;
        const int count = m_editor->ReplaceAll(what, e.GetReplaceString(), sci);
        m_status->SetMessage(wxString::Format("%d penggantian", count), StatusBar::ToneOk);
    }
}
