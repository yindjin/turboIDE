#pragma once
#include "git/Git.h"

#include <wx/string.h>

#include <vector>

class wxWindow;

// Dialog kecil untuk enam aksi git. Semuanya dibuat saat dipakai dan langsung
// dihancurkan setelah ditutup (tidak ada panel git yang hidup di latar belakang).

struct GitInitInput {
    wxString dir, branch, remote;
};
bool ShowGitInitDialog(wxWindow* parent, const wxString& suggestedDir, GitInitInput* out);

struct GitCloneInput {
    wxString url, dest;
};
bool ShowGitCloneDialog(wxWindow* parent, GitCloneInput* out);

struct GitCommitInput {
    std::vector<wxString> paths;  // kosong = semua perubahan
    wxString message;
    bool push = false;
    wxString name, email;  // diisi bila identitas git belum ada
};
// merging = sedang merge (setelah pull conflict): git hanya mengizinkan commit semua file.
bool ShowGitCommitDialog(wxWindow* parent, const wxString& root, const wxString& branch,
                         const std::vector<git::Change>& changes, bool needIdentity, bool merging,
                         GitCommitInput* out);

struct GitBranchChoice {
    wxString name;
    git::SwitchKind kind = git::SwitchKind::Local;
};
bool ShowGitBranchDialog(wxWindow* parent, const wxString& root, const git::Head& head,
                         const std::vector<git::Branch>& branches, GitBranchChoice* out);

// turboIDE dijalankan git/ssh sebagai askpass: tampilkan pertanyaannya, cetak
// jawaban ke stdout untuk git (tidak disimpan). Hasil = exit code proses.
int RunGitAskpass(const wxString& prompt);
