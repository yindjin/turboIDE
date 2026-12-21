// Menu Git: create, clone, commit, pull, push, switch branch — sengaja hanya itu.
// Semua perintah memakai git CLI yang terpasang dan berjalan lewat Runner (output
// di panel Output, bisa di-Stop). Tidak ada pemantauan repo di latar belakang:
// branch di status bar dibaca dari .git/HEAD saat proyek/tab/jendela berganti.
#include "app/MainFrame.h"

#include "app/Ids.h"
#include "build/Runner.h"
#include "build/Toolchains.h"
#include "editor/EditorView.h"
#include "git/Git.h"
#include "git/GitDialogs.h"
#include "git/GitHistory.h"
#include "ui/FlatToolBar.h"
#include "ui/OutputPanel.h"
#include "ui/ProjectTree.h"
#include "ui/StatusBar.h"

#include <wx/button.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/tokenzr.h>
#include <wx/textdlg.h>
#include <wx/utils.h>

#include <algorithm>

void MainFrame::BindGitEvents() {
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitInit(); }, ID_GIT_INIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitClone(); }, ID_GIT_CLONE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitCommit(); }, ID_GIT_COMMIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitPull(); }, ID_GIT_PULL);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitPush(); }, ID_GIT_PUSH);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitBranch(); }, ID_GIT_BRANCH);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OnGitHistory(); }, ID_GIT_HISTORY);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ShowGitToolbarMenu(); }, ID_GIT_TOOLBAR);
    Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent& e) {
        const bool idle = !m_gitBusy && !m_runner->Running();
        if (e.GetId() == ID_GIT_INIT) e.Enable(idle && m_gitRoot.empty());
        else if (e.GetId() == ID_GIT_CLONE) e.Enable(idle);
        else if (e.GetId() == ID_GIT_HISTORY) e.Enable(!m_gitRoot.empty());  // baca-saja: boleh saat sibuk
        else e.Enable(idle && !m_gitRoot.empty());
    }, ID_GIT_INIT, ID_GIT_HISTORY);
}

// Tombol Git di toolbar: menu yang sama dengan menu bar, muncul di bawah tombolnya.
std::unique_ptr<wxMenu> MainFrame::MakeGitToolbarMenu() {
    auto menu = std::make_unique<wxMenu>();  // shortcut sama dengan menu bar (Ctrl tampil sebagai ⌘ di macOS)
    menu->Append(ID_GIT_COMMIT, "Commit…\tCtrl+K");
    menu->Append(ID_GIT_PULL, "Pull\tCtrl+T");
    menu->Append(ID_GIT_PUSH, "Push\tCtrl+Shift+K");
    menu->AppendSeparator();
    menu->Append(ID_GIT_BRANCH, "Switch Branch…");
    menu->Append(ID_GIT_HISTORY, "History…");
    menu->AppendSeparator();
    menu->Append(ID_GIT_INIT, "Create Repository…");
    menu->Append(ID_GIT_CLONE, "Clone…");
    return menu;
}

void MainFrame::ShowGitToolbarMenu() {
    RefreshGit();
    std::unique_ptr<wxMenu> menu = MakeGitToolbarMenu();
    const wxRect r = m_toolbar->ToolRect(ID_GIT_TOOLBAR);
    m_toolbar->PopupMenu(menu.get(), r.IsEmpty() ? wxDefaultPosition : r.GetBottomLeft());
}

void MainFrame::OnGitHistory() {
    RefreshGit();
    if (m_gitRoot.empty()) {
        m_status->SetMessage("Folder ini belum repository git.", StatusBar::ToneError);
        return;
    }
    if (m_historyWin) {
        m_historyWin->Reload();
        m_historyWin->Raise();
        return;
    }
    m_historyWin = new GitHistoryFrame(this, m_gitRoot, [this](const wxString& file) {
        OpenFile(file);
        Raise();
    });
    m_historyWin->Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
        m_historyWin = nullptr;  // jendela dihancurkan wx setelah ini
        e.Skip();
    });
    m_historyWin->Show();
}

wxString MainFrame::GitBaseDir() const {
    if (!m_projectDir.empty()) return m_projectDir;
    if (Document* d = Active(); d && !d->path.empty()) return wxFileName(d->path).GetPath();
    return {};
}

void MainFrame::RefreshGit() {
    m_gitRoot = git::FindRoot(GitBaseDir());
    const git::Head h = m_gitRoot.empty() ? git::Head() : git::ReadHead(m_gitRoot);
    m_status->SetText(StatusBar::Branch, h.ok ? "⎇ " + h.Label() : wxString());
    if (m_historyWin) m_historyWin->SetRoot(m_gitRoot);  // proyek berganti → history ikut
}

bool MainFrame::GitReady(bool needRepo) {
    if (m_gitBusy || m_runner->Running()) {
        m_status->SetMessage("Masih ada proses berjalan — tunggu atau tekan Stop.", StatusBar::ToneError);
        return false;
    }
    if (git::Exe().empty()) {
        wxMessageBox("Git belum terpasang di komputer ini.\n\nInstall: " + toolchains::InstallHint("git") +
                         "\n\nSetelah terpasang, buka ulang turboIDE (atau atur path-nya di Settings).",
                     "turboIDE — Git", wxICON_INFORMATION, this);
        return false;
    }
    if (needRepo) {
        RefreshGit();
        if (m_gitRoot.empty()) {
            m_status->SetMessage("Folder ini belum repository git — pakai Git › Create Repository atau Clone.",
                                 StatusBar::ToneError);
            return false;
        }
    }
    m_status->ClearTransient();
    return true;
}

// Pull, commit, dan pindah branch bekerja pada isi file di disk.
bool MainFrame::SaveForGit() {
    int dirty = 0;
    for (const auto& d : m_docs)
        if (d->modified && !d->path.empty()) ++dirty;
    if (dirty == 0) return true;
    wxMessageDialog ask(this, wxString::Format("%d file belum disimpan. Simpan dulu sebelum menjalankan git?", dirty),
                        "turboIDE — Git", wxOK | wxCANCEL | wxICON_QUESTION);
    ask.SetOKCancelLabels("Simpan semua", "Batal");
    return ask.ShowModal() == wxID_OK && SaveAll();
}

void MainFrame::RunGit(const wxString& label, std::vector<BuildStep> steps, std::function<void(bool)> after) {
    std::vector<wxString> temps;  // pesan/daftar file sementara: hapus juga bila langkah gagal di tengah
    for (const BuildStep& s : steps)
        for (const wxString& f : s.tempFiles) temps.push_back(f);
    m_gitBusy = true;
    ShowPane(m_output, true);
    m_output->Clear();
    m_output->Info("▶ Git · " + label, kOutInfo);
    m_status->SetMessage("Git: " + label + "…", StatusBar::ToneBusy);
    m_toolbar->EnableTool(ID_STOP, true);
    m_runner->Run(std::move(steps), [this, label, temps, after](bool ok) {
        for (const wxString& f : temps)
            if (wxFileName::FileExists(f)) wxRemoveFile(f);
        m_gitBusy = false;
        m_toolbar->EnableTool(ID_STOP, false);
        RefreshGit();
        if (!m_projectDir.empty()) m_tree->RefreshTree();
        if (m_historyWin) m_historyWin->Reload();
        CheckExternalChanges();  // pull / pindah branch mengubah file yang sedang terbuka
        m_status->SetMessage(ok ? "✔ Git: " + label + " selesai" : "✘ Git: " + label + " gagal — lihat Output",
                             ok ? StatusBar::ToneOk : StatusBar::ToneError);
        if (after) after(ok);
    });
}

void MainFrame::OnGitInit() {
    if (!GitReady(false)) return;
    GitInitInput in;
    if (!ShowGitInitDialog(this, GitBaseDir().empty() ? wxGetHomeDir() : GitBaseDir(), &in)) return;
    const wxString dir = in.dir;
    RunGit("Create repository", git::PlanInit(in.dir, in.branch, in.remote), [this, dir](bool ok) {
        if (!ok) return;
        if (m_projectDir.empty() || !wxFileName::DirName(m_projectDir).SameAs(wxFileName::DirName(dir))) OpenFolder(dir);
        m_output->Info("Repository siap. Commit pertama: Git › Commit.", kOutOk);
    });
}

void MainFrame::OnGitClone() {
    if (!GitReady(false)) return;
    GitCloneInput in;
    if (!ShowGitCloneDialog(this, &in)) return;
    const wxString dest = in.dest;
    RunGit("Clone", git::PlanClone(in.url, in.dest), [this, dest](bool ok) {
        if (ok) OpenFolder(dest);
    });
}

void MainFrame::OnGitCommit() {
    if (!GitReady(true) || !SaveForGit()) return;
    std::string st;
    {
        wxBusyCursor busy;
        git::Query(m_gitRoot, {"status", "--porcelain=v1", "-z"}, &st);
    }
    const std::vector<git::Change> changes = git::ParseStatusZ(st);
    if (changes.empty()) {
        m_status->SetMessage("Tidak ada perubahan untuk di-commit.", StatusBar::ToneOk);
        return;
    }
    const bool needIdentity =
        git::Query(m_gitRoot, {"config", "user.name"}) != 0 || git::Query(m_gitRoot, {"config", "user.email"}) != 0;
    const bool merging = wxFileName::FileExists(wxFileName(git::GitDir(m_gitRoot), "MERGE_HEAD").GetFullPath());
    GitCommitInput in;
    if (!ShowGitCommitDialog(this, m_gitRoot, git::ReadHead(m_gitRoot).Label(), changes, needIdentity, merging, &in))
        return;
    std::vector<BuildStep> steps;
    if (needIdentity)
        for (BuildStep& s : git::PlanIdentity(m_gitRoot, in.name, in.email)) steps.push_back(s);
    for (BuildStep& s : git::PlanCommit(m_gitRoot, in.paths, in.message)) steps.push_back(s);
    if (in.push && !PreparePush(true, &steps)) {
        for (const BuildStep& s : steps)  // batal di tengah: jangan tinggalkan file sementara
            for (const wxString& f : s.tempFiles) wxRemoveFile(f);
        return;
    }
    RunGit(in.push ? "Commit & Push" : "Commit", std::move(steps));
}

bool MainFrame::PreparePush(bool willCommit, std::vector<BuildStep>* steps) {
    const git::Head h = git::ReadHead(m_gitRoot);
    if (h.branch.empty()) {
        wxMessageBox("Tidak sedang berada di sebuah branch (detached HEAD).\nPindah ke branch dulu lewat Git › Switch "
                     "Branch.",
                     "turboIDE — Git", wxICON_INFORMATION, this);
        return false;
    }
    if (!willCommit && git::Query(m_gitRoot, {"rev-parse", "-q", "--verify", "HEAD"}) != 0) {
        m_status->SetMessage("Belum ada commit untuk di-push — Commit dulu.", StatusBar::ToneError);
        return false;
    }
    if (git::Query(m_gitRoot, {"rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{u}"}) == 0) {
        for (BuildStep& s : git::PlanPush(m_gitRoot, "", "", false)) steps->push_back(s);
        return true;
    }
    // Branch belum punya upstream: push pertama ke "origin" (atau satu-satunya remote).
    std::string out;
    git::Query(m_gitRoot, {"remote"}, &out);
    wxArrayString remotes;
    for (wxString r : wxSplit(wxString::FromUTF8(out), '\n', '\0'))
        if (!r.Trim().empty()) remotes.Add(r);
    wxString remote = remotes.Index("origin") != wxNOT_FOUND ? wxString("origin") : remotes.empty() ? wxString() : remotes[0];
    if (remote.empty()) {
        wxTextEntryDialog ask(this,
                              "Repository ini belum terhubung ke GitHub/GitLab.\n\nURL repository (buat repo kosong "
                              "di situsnya dulu), mis.\nhttps://github.com/user/repo.git",
                              "Git — Push pertama");
        if (auto* ok = wxDynamicCast(ask.FindWindow(wxID_OK), wxButton)) ok->SetLabel("Push");
        if (auto* cancel = wxDynamicCast(ask.FindWindow(wxID_CANCEL), wxButton)) cancel->SetLabel("Batal");
        if (ask.ShowModal() != wxID_OK) return false;
        wxString url = ask.GetValue();
        url.Trim().Trim(false);
        if (url.empty()) return false;
        for (BuildStep& s : git::PlanAddRemote(m_gitRoot, url)) steps->push_back(s);
        remote = "origin";
    }
    for (BuildStep& s : git::PlanPush(m_gitRoot, remote, h.branch, true)) steps->push_back(s);
    return true;
}

void MainFrame::OnGitPush() {
    if (!GitReady(true)) return;
    std::vector<BuildStep> steps;
    if (!PreparePush(false, &steps)) return;
    RunGit("Push", std::move(steps));
}

void MainFrame::OnGitPull() {
    if (!GitReady(true) || !SaveForGit()) return;
    const git::Head h = git::ReadHead(m_gitRoot);
    if (h.branch.empty()) {
        m_status->SetMessage("Detached HEAD: pindah ke sebuah branch dulu (Git › Switch Branch).", StatusBar::ToneError);
        return;
    }
    if (git::Query(m_gitRoot, {"rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{u}"}) != 0) {
        m_status->SetMessage("Branch '" + h.branch + "' belum terhubung ke remote — Push dulu untuk menghubungkannya.",
                             StatusBar::ToneError);
        return;
    }
    // Hormati pull.rebase / pull.ff milik pengguna; bila belum diatur, merge biasa.
    const bool explicitMerge = git::Query(m_gitRoot, {"config", "--get", "pull.rebase"}) != 0 &&
                               git::Query(m_gitRoot, {"config", "--get", "pull.ff"}) != 0;
    const wxString root = m_gitRoot;
    RunGit("Pull", git::PlanPull(m_gitRoot, explicitMerge), [this, root](bool ok) {
        if (ok) return;
        std::string out;
        git::Query(root, {"diff", "--name-only", "--diff-filter=U", "-z"}, &out);
        const std::vector<wxString> files = git::SplitNul(out);
        for (const wxString& f : files) {
            ErrorLoc loc;
            loc.file = root + wxFileName::GetPathSeparator() + f;
            loc.line = std::max(1, git::FirstConflictLine(loc.file));
            m_output->AppendLine(("CONFLICT  " + f).utf8_string(), kOutLinkErr, &loc);
        }
        if (files.empty()) return;
        m_output->Info("Klik file di atas, perbaiki bagian <<<<<<< … >>>>>>>, simpan, lalu Git › Commit.", kOutInfo);
        m_status->SetMessage(wxString::Format("✘ Pull: %zu file conflict — klik baris merah di Output", files.size()),
                             StatusBar::ToneError);
    });
}

void MainFrame::OnGitBranch() {
    if (!GitReady(true)) return;
    std::string refs;
    git::Query(m_gitRoot, {"for-each-ref", "--format=%(refname)%09%(HEAD)%09%(upstream:short)", "refs/heads", "refs/remotes"},
               &refs);
    const git::Head head = git::ReadHead(m_gitRoot);
    GitBranchChoice c;
    if (!ShowGitBranchDialog(this, m_gitRoot, head, git::ParseRefs(refs), &c)) return;
    if (!SaveForGit()) return;
    RunGit("Switch branch → " + c.name, git::PlanSwitch(m_gitRoot, c.name, c.kind));
}
