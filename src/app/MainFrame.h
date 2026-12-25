#pragma once
#include "ai/AiPanel.h"
#include "build/BuildPlan.h"
#include "build/ProjectSettings.h"
#include "editor/Document.h"

#include <wx/aui/framemanager.h>
#include <wx/fdrepdlg.h>
#include <wx/filehistory.h>
#include <wx/frame.h>
#include <wx/timer.h>

#include <functional>
#include <memory>
#include <vector>
#include <string>

class ApiBackend;
class EditorView;
class FlatToolBar;
class OutputPanel;
class ProjectTree;
class GitHistoryFrame;
class Runner;
class SshTunnels;
class StatusBar;
class TabBar;
class WelcomePanel;

class MainFrame : public wxFrame, public AiHost {
public:
    explicit MainFrame(const wxArrayString& files);
    ~MainFrame() override;

    void OpenFiles(const wxArrayString& files);
    bool OpenFile(const wxString& path, int line = -1, int col = 0);
    void OpenFolder(const wxString& dir);
    void StartMemorySelfTest(long limitMb);
    // Uji visual: render jendela ke PNG lalu keluar. now = false: di akhir uji lain yang sedang dijalankan.
    void StartScreenshot(const wxString& pngPath, bool now);
    // Uji alur build tanpa klik: jalankan aksi pada file aktif, cetak Output, lalu keluar.
    void StartBuildSelfTest(const wxString& action, const wxString& stdinText);
    void ShowAiOnStart() { OpenAi(); }
    void StartAiSelfTest(const wxString& prompt);
    void StartEditorSelfTest();  // --selftest-editor: uji komponen editor asli, lalu keluar

    // AiHost
    wxString AiActiveFileName() override;
    std::string AiActiveFileText(size_t maxBytes, wxString* lang) override;
    std::string AiSelection() override;
    bool AiSelectedLines(int* first, int* last) override;
    bool AiSaveActiveFile(wxString* path) override;
    wxString AiWorkDir() override;
    void AiInsertCode(const wxString& code, bool replaceSelection) override;
    void AiOpenFile(const wxString& path, int line) override;
    void AiNotify(const wxString& text) override;
    ApiBackend* AiApi() override;

private:
    // UI
    void BuildMenus();
    void BuildToolbar();
    void BuildLayout();
    void BindEvents();
    void ApplyTheme();
    void SetDarkTheme(bool dark);
    void ShowEditorOrWelcome();
    void ShowPane(wxWindow* w, bool show);
    void TogglePane(wxWindow* w);
    void ToggleAi();  // selama agent-nya berjalan, panelnya hanya disembunyikan
    void OpenAi(bool signIn = false);
    void DestroyAiPanel();
    void SyncMenuChecks();

    // Dokumen
    Document* Active() const;
    int IndexOf(const Document* d) const;
    Document* NewDocument();
    void Activate(int idx);
    bool CloseDoc(int idx);
    bool Save(Document* d, bool saveAs);
    bool SaveAll();
    bool ConfirmSave(Document* d);
    void UpdateTab(Document* d);
    void UpdateTitle();
    void UpdateStatus();
    void SampleRam();
    void UpdateRam();
    bool Reload(Document* d);     // baca ulang dari disk; tab yang tampil tidak berganti
    void CheckExternalChanges();  // tab yang berubah di disk: muat ulang, atau tanya kalau ada editan
    void PollDisk();              // tiap detik: tree, tab aktif, dan branch ikut perubahan program lain
    void OnStatusClick(int field, const wxPoint& screenPos);
    void OnEditCommand(wxCommandEvent& e);
    std::string DocHead(Document* d);

    // Sesi
    void SaveSession();
    void RestoreSession();

    // Build & run (MainFrameBuild.cpp)
    void DoBuild(BuildAction action);
    void RunInternalCheck(const BuildPlan& plan, Document* d, const std::string& text);
    void OnBuildFinished(bool ok);
    void JumpTo(const ErrorLoc& loc);
    void SetJavaTool(JavaTool tool);

    // Git (MainFrameGit.cpp): git CLI terpasang, dijalankan lewat Runner → panel Output.
    void BindGitEvents();
    void RefreshGit();  // repo & branch dibaca dari .git (tanpa proses), ke status bar
    wxString GitBaseDir() const;
    bool GitReady(bool needRepo);
    bool SaveForGit();
    bool PreparePush(bool willCommit, std::vector<BuildStep>* steps);
    void RunGit(const wxString& label, std::vector<BuildStep> steps, std::function<void(bool)> after = {});
    void OnGitInit();
    void OnGitClone();
    void OnGitCommit();
    void OnGitPull();
    void OnGitPush();
    void OnGitBranch();
    void OnGitHistory();
    void ShowGitToolbarMenu();
    std::unique_ptr<wxMenu> MakeGitToolbarMenu();

    // Find / replace
    void ShowFind(bool replace);
    bool FindText(const wxString& what, int flags, bool quiet = false);
    void OnFindEvent(wxFindDialogEvent& e);

    void OnClose(wxCloseEvent& e);

    wxAuiManager m_aui;
    wxPanel* m_root = nullptr;
    FlatToolBar* m_toolbar = nullptr;
    StatusBar* m_status = nullptr;
    wxPanel* m_editorPane = nullptr;
    TabBar* m_tabs = nullptr;
    EditorView* m_editor = nullptr;
    WelcomePanel* m_welcome = nullptr;
    ProjectTree* m_tree = nullptr;
    OutputPanel* m_output = nullptr;
    AiPanel* m_ai = nullptr;

    std::vector<std::unique_ptr<Document>> m_docs;
    int m_active = -1;
    int m_untitled = 0;
    wxString m_projectDir;
    ProjectSettings m_ps;

    std::unique_ptr<Runner> m_runner;
    std::unique_ptr<SshTunnels> m_tunnels;  // SSH tunnel database, dipakai ulang selama hidup
    wxString m_lastTunnel, m_tunnelLabel;   // tunnel yang dipakai run SQL terakhir
    std::unique_ptr<ApiBackend> m_api;

    wxFileHistory m_history;
    wxMenu* m_recentMenu = nullptr;
    wxFindReplaceData m_findData;
    wxFindReplaceDialog* m_findDlg = nullptr;
    wxTimer m_ramTimer, m_pollTimer, m_selfTestTimer;
    size_t m_ramLow = 0;  // RAM terkecil sejak label terakhir diperbarui
    long m_selfTestLimit = 0;
    wxString m_shotPath;
    std::vector<double> m_selfSamples;
    wxString m_selfBuild, m_selfStdin;
    bool m_lastPlanFailed = false;
    wxTimer m_selfBuildTimer;
    void FinishBuildSelfTest(bool ok);
    bool m_checkingFiles = false;
    bool m_closing = false;
    wxString m_gitRoot;  // repo yang memuat proyek / file aktif ("" = bukan repo)
    GitHistoryFrame* m_historyWin = nullptr;  // jendela History bila sedang terbuka
    bool m_gitBusy = false;
};
