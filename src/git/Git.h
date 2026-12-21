#pragma once
#include "build/Runner.h"

#include <wx/string.h>

#include <map>
#include <string>
#include <vector>

// Git lewat git CLI yang sudah terpasang (tanpa libgit2): perintah dijalankan
// sebagai proses terpisah hanya saat dipakai, jadi turboIDE tidak menanggung
// memorinya. Login GitHub/GitLab dikerjakan credential helper milik git; bila
// git perlu bertanya, ia memanggil turboIDE sebagai askpass (lihat Env()).
namespace git {

// --- repo, tanpa menjalankan proses -------------------------------------------
wxString FindRoot(const wxString& startDir);  // folder yang memuat .git; "" = bukan repo
wxString GitDir(const wxString& root);        // folder .git (ikuti "gitdir:" worktree/submodule)

struct Head {
    bool ok = false;
    wxString branch;  // kosong bila detached
    wxString sha;     // commit bila detached
    wxString Label() const;  // "main" atau "(detached 1a2b3c4)"
};
Head ReadHead(const wxString& root);

// --- keluaran git ---------------------------------------------------------------
struct Change {
    wxString path;  // relatif terhadap root (folder untracked diakhiri "/")
    wxString orig;  // path lama untuk rename/copy
    char x = ' ';   // status index
    char y = ' ';   // status worktree
    bool Untracked() const { return x == '?'; }
    bool Conflict() const;
    wxString Label() const;  // "M", "baru", "hapus", "rename", "conflict", …
};
std::vector<Change> ParseStatusZ(const std::string& out);  // git status --porcelain=v1 -z

struct Branch {
    wxString name;      // "main" atau "origin/fitur" (remote)
    bool remote = false;
    bool current = false;
    wxString upstream;  // "origin/main" bila branch lokal punya upstream
};
// git for-each-ref --format=%(refname)%09%(HEAD)%09%(upstream:short) refs/heads refs/remotes
std::vector<Branch> ParseRefs(const std::string& out);
// Branch remote yang belum punya pasangan lokal (untuk "checkout --track").
std::vector<Branch> RemoteOnly(const std::vector<Branch>& all);

// git log --graph --format=%x1f%h%x1f%D%x1f%s%x1f%an%x1f%ar : baris grafik + kolom commit.
// Baris yang hanya berisi grafik ("|/", "| |") punya hash kosong.
struct LogLine {
    wxString graph, hash, refs, subject, author, when;
};
std::vector<LogLine> ParseGraphLog(const std::string& out);
wxString PrettyGraph(const wxString& graph);  // '*' → '●', '|' → '│' (lebar kolom tetap)
// git reflog --date=relative --format=%h%x1f%gs%x1f%gd : pergerakan HEAD (checkout, commit, reset…)
struct RefLogLine {
    wxString hash, action, when;
};
std::vector<RefLogLine> ParseReflog(const std::string& out);

wxString RepoNameFromUrl(const wxString& url);  // "https://…/repo.git" → "repo"
std::vector<wxString> SplitNul(const std::string& out);
int FirstConflictLine(const wxString& file);  // baris "<<<<<<< " pertama (1-based), 0 bila tak ada

// --- menjalankan git --------------------------------------------------------------
wxString Exe();  // path git, "" bila tidak terpasang
// Lingkungan untuk semua perintah git: askpass = turboIDE, tanpa editor/pager/prompt
// terminal (tidak ada TTY di aplikasi GUI).
std::map<wxString, wxString> Env();
// Perintah lokal singkat (status, daftar branch): sinkron, keluaran mentah dalam byte.
// Hasil = exit code git (-1 bila git tidak bisa dijalankan).
int Query(const wxString& root, const std::vector<wxString>& args, std::string* out = nullptr,
          std::string* err = nullptr);

// --- rencana langkah: dijalankan Runner, keluarannya tampil di panel Output --------
BuildStep Step(const wxString& title, const wxString& cwd, const std::vector<wxString>& args);
std::vector<BuildStep> PlanInit(const wxString& dir, const wxString& branch, const wxString& remoteUrl);
std::vector<BuildStep> PlanClone(const wxString& url, const wxString& dest);
std::vector<BuildStep> PlanIdentity(const wxString& root, const wxString& name, const wxString& email);  // --global
// paths kosong = semua perubahan. Pesan & daftar path lewat file sementara (aman
// untuk kutip, baris baru, dan ribuan file).
std::vector<BuildStep> PlanCommit(const wxString& root, const std::vector<wxString>& paths, const wxString& message);
std::vector<BuildStep> PlanAddRemote(const wxString& root, const wxString& url);  // sebagai "origin"
std::vector<BuildStep> PlanPush(const wxString& root, const wxString& remote, const wxString& branch,
                                bool setUpstream);
std::vector<BuildStep> PlanPull(const wxString& root, bool explicitMerge);
enum class SwitchKind { Local, TrackRemote, Create };
std::vector<BuildStep> PlanSwitch(const wxString& root, const wxString& name, SwitchKind kind);

}  // namespace git
