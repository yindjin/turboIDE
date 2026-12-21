#include "git/GitDialogs.h"

#include "ui/Label.h"
#include "util/Config.h"
#include "util/Platform.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/checklst.h>
#include <wx/dialog.h>
#include <wx/dirdlg.h>
#include <wx/filename.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>

#include <cstdio>

namespace {

wxStaticText* Text(wxWindow* parent, const wxString& s, int wrap = 0) {
    auto* t = new wxStaticText(parent, wxID_ANY, NoMnemonic(s));
    if (wrap > 0) t->Wrap(wrap);
    return t;
}

// Kolom path + tombol "Pilih…" (wxDirDialog).
wxTextCtrl* FolderRow(wxDialog* dlg, wxSizer* grid, const wxString& label, const wxString& value) {
    grid->Add(Text(dlg, label), 0, wxALIGN_CENTER_VERTICAL);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* field = new wxTextCtrl(dlg, wxID_ANY, value, wxDefaultPosition, wxSize(dlg->FromDIP(320), -1));
    auto* pick = new wxButton(dlg, wxID_ANY, "Pilih…");
    row->Add(field, 1, wxRIGHT, dlg->FromDIP(6));
    row->Add(pick, 0);
    grid->Add(row, 1, wxEXPAND);
    pick->Bind(wxEVT_BUTTON, [dlg, field](wxCommandEvent&) {
        const wxString d = wxDirSelector("Pilih folder", field->GetValue(), wxDD_DEFAULT_STYLE, wxDefaultPosition, dlg);
        if (!d.empty()) field->SetValue(d);
    });
    return field;
}

void Error(wxWindow* parent, const wxString& msg) { wxMessageBox(msg, "turboIDE — Git", wxICON_WARNING, parent); }

// Tombol OK/Batal standar dengan label sendiri.
wxSizer* Buttons(wxDialog* dlg, const wxString& okLabel) {
    wxSizer* s = dlg->CreateStdDialogButtonSizer(wxOK | wxCANCEL);
    if (auto* ok = wxDynamicCast(dlg->FindWindow(wxID_OK), wxButton)) ok->SetLabel(okLabel);
    if (auto* cancel = wxDynamicCast(dlg->FindWindow(wxID_CANCEL), wxButton)) cancel->SetLabel("Batal");
    return s;
}

bool ValidBranchName(const wxString& root, const wxString& name) {
    // Aturan nama dari git sendiri; nama yang diawali "-" ditolak sebelum jadi argumen.
    return !name.empty() && !name.StartsWith("-") && git::Query(root, {"check-ref-format", "--branch", name}) == 0;
}

wxString DefaultCloneParent() {
    wxString d = config::Str("git/clone_parent");
    if (d.empty() || !wxFileName::DirExists(d)) d = wxStandardPaths::Get().GetDocumentsDir();
    return d;
}

}  // namespace

bool ShowGitInitDialog(wxWindow* parent, const wxString& suggestedDir, GitInitInput* out) {
    wxDialog dlg(parent, wxID_ANY, "Git — Create Repository");
    const int gap = dlg.FromDIP(8);
    auto* grid = new wxFlexGridSizer(2, gap, gap);
    grid->AddGrowableCol(1);
    wxTextCtrl* dir = FolderRow(&dlg, grid, "Folder", suggestedDir);
    grid->Add(Text(&dlg, "Branch awal"), 0, wxALIGN_CENTER_VERTICAL);
    auto* branch = new wxTextCtrl(&dlg, wxID_ANY, "main");
    grid->Add(branch, 1, wxEXPAND);
    grid->Add(Text(&dlg, "Remote (opsional)"), 0, wxALIGN_CENTER_VERTICAL);
    auto* remote = new wxTextCtrl(&dlg, wxID_ANY);
    remote->SetHint("https://github.com/user/repo.git");
    grid->Add(remote, 1, wxEXPAND);
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(grid, 0, wxEXPAND | wxALL, gap);
    top->Add(Text(&dlg, "Membuat folder .git di folder ini. URL repository GitHub/GitLab boleh dikosongkan — "
                        "nanti ditanyakan saat Push pertama.",
                  dlg.FromDIP(440)),
             0, wxLEFT | wxRIGHT, gap);
    top->Add(Buttons(&dlg, "Buat repository"), 0, wxEXPAND | wxALL, gap);
    dlg.SetSizerAndFit(top);
    dlg.CentreOnParent();
    dlg.Bind(wxEVT_BUTTON, [&](wxCommandEvent& e) {
        const wxString d = dir->GetValue().Strip(wxString::both);
        if (d.empty() || !wxFileName::DirExists(d)) return Error(&dlg, "Folder tidak ditemukan.");
        const wxString existing = git::FindRoot(d);
        if (!existing.empty()) return Error(&dlg, "Folder ini sudah termasuk repository git:\n" + existing);
        if (!ValidBranchName(d, branch->GetValue().Strip(wxString::both)))
            return Error(&dlg, "Nama branch tidak valid (contoh yang benar: main).");
        e.Skip();
    }, wxID_OK);
    if (dlg.ShowModal() != wxID_OK) return false;
    out->dir = dir->GetValue().Strip(wxString::both);
    out->branch = branch->GetValue().Strip(wxString::both);
    out->remote = remote->GetValue().Strip(wxString::both);
    return true;
}

bool ShowGitCloneDialog(wxWindow* parent, GitCloneInput* out) {
    wxDialog dlg(parent, wxID_ANY, "Git — Clone");
    const int gap = dlg.FromDIP(8);
    auto* grid = new wxFlexGridSizer(2, gap, gap);
    grid->AddGrowableCol(1);
    grid->Add(Text(&dlg, "URL repository"), 0, wxALIGN_CENTER_VERTICAL);
    auto* url = new wxTextCtrl(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(dlg.FromDIP(320), -1));
    url->SetHint("https://github.com/user/repo.git  atau  git@gitlab.com:user/repo.git");
    grid->Add(url, 1, wxEXPAND);
    wxTextCtrl* parentDir = FolderRow(&dlg, grid, "Simpan di", DefaultCloneParent());
    grid->Add(Text(&dlg, "Nama folder"), 0, wxALIGN_CENTER_VERTICAL);
    auto* name = new wxTextCtrl(&dlg, wxID_ANY);
    grid->Add(name, 1, wxEXPAND);
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(grid, 0, wxEXPAND | wxALL, gap);
    top->Add(Text(&dlg, "Setelah selesai, folder hasil clone langsung dibuka sebagai proyek.", dlg.FromDIP(440)), 0,
             wxLEFT | wxRIGHT, gap);
    top->Add(Buttons(&dlg, "Clone"), 0, wxEXPAND | wxALL, gap);
    dlg.SetSizerAndFit(top);
    dlg.CentreOnParent();
    // Nama folder mengikuti URL sampai user mengubahnya sendiri.
    bool nameEdited = false;
    url->Bind(wxEVT_TEXT, [&](wxCommandEvent&) {
        if (!nameEdited) name->ChangeValue(git::RepoNameFromUrl(url->GetValue()));
    });
    name->Bind(wxEVT_TEXT, [&](wxCommandEvent&) { nameEdited = !name->IsEmpty(); });
    auto dest = [&] { return wxFileName(parentDir->GetValue().Strip(wxString::both), name->GetValue().Strip(wxString::both)).GetFullPath(); };
    dlg.Bind(wxEVT_BUTTON, [&](wxCommandEvent& e) {
        if (url->GetValue().Strip(wxString::both).empty()) return Error(&dlg, "Isi URL repository.");
        if (!wxFileName::DirExists(parentDir->GetValue().Strip(wxString::both))) return Error(&dlg, "Folder tujuan tidak ditemukan.");
        if (name->GetValue().Strip(wxString::both).empty()) return Error(&dlg, "Isi nama folder.");
        if (wxFileName::Exists(dest())) return Error(&dlg, "Sudah ada file/folder dengan nama itu:\n" + dest());
        e.Skip();
    }, wxID_OK);
    if (dlg.ShowModal() != wxID_OK) return false;
    out->url = url->GetValue().Strip(wxString::both);
    out->dest = dest();
    config::Set("git/clone_parent", parentDir->GetValue().Strip(wxString::both));
    return true;
}

bool ShowGitCommitDialog(wxWindow* parent, const wxString& root, const wxString& branch,
                         const std::vector<git::Change>& changes, bool needIdentity, bool merging,
                         GitCommitInput* out) {
    wxDialog dlg(parent, wxID_ANY, "Git — Commit", wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    const int gap = dlg.FromDIP(8);
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(Text(&dlg, wxString::Format("Branch %s · %zu file berubah", branch, changes.size())), 0,
             wxLEFT | wxRIGHT | wxTOP, gap);
    wxArrayString items;
    for (const git::Change& c : changes)
        items.Add("[" + c.Label() + "]  " + c.path + (c.orig.empty() ? wxString() : "  ← " + c.orig));
    auto* list = new wxCheckListBox(&dlg, wxID_ANY, wxDefaultPosition, dlg.FromDIP(wxSize(480, 200)), items);
    for (unsigned i = 0; i < list->GetCount(); ++i) list->Check(i, true);
    platform::TightenCheckList(list);
    auto* all = new wxCheckBox(&dlg, wxID_ANY, "Pilih semua");
    all->SetValue(true);
    if (merging) {
        list->Disable();
        all->Disable();
    }
    top->Add(list, 1, wxEXPAND | wxALL, gap);
    top->Add(all, 0, wxLEFT | wxRIGHT, gap);
    if (merging)
        top->Add(Text(&dlg, "Sedang merge (setelah Pull): semua file di-commit sekaligus.", dlg.FromDIP(480)), 0,
                 wxLEFT | wxRIGHT | wxTOP, gap);
    auto* msg = new wxTextCtrl(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, dlg.FromDIP(wxSize(480, 80)),
                               wxTE_MULTILINE);
    msg->SetHint("Pesan commit — ringkasan di baris pertama");
    top->Add(msg, 0, wxEXPAND | wxALL, gap);
    wxTextCtrl* name = nullptr;
    wxTextCtrl* email = nullptr;
    if (needIdentity) {
        top->Add(Text(&dlg, "Git belum tahu nama & email Anda (dicatat di setiap commit). Disimpan ke konfigurasi git "
                            "global komputer ini.",
                      dlg.FromDIP(480)),
                 0, wxLEFT | wxRIGHT, gap);
        auto* grid = new wxFlexGridSizer(2, gap, gap);
        grid->AddGrowableCol(1);
        grid->Add(Text(&dlg, "Nama"), 0, wxALIGN_CENTER_VERTICAL);
        name = new wxTextCtrl(&dlg, wxID_ANY);
        grid->Add(name, 1, wxEXPAND);
        grid->Add(Text(&dlg, "Email"), 0, wxALIGN_CENTER_VERTICAL);
        email = new wxTextCtrl(&dlg, wxID_ANY);
        email->SetHint("email akun GitHub/GitLab");
        grid->Add(email, 1, wxEXPAND);
        top->Add(grid, 0, wxEXPAND | wxALL, gap);
    }
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->AddStretchSpacer();
    auto* cancel = new wxButton(&dlg, wxID_CANCEL, "Batal");
    auto* commitPush = new wxButton(&dlg, wxID_ANY, "Commit && Push");
    auto* commit = new wxButton(&dlg, wxID_OK, "Commit");
    row->Add(cancel, 0, wxRIGHT, gap);
    row->Add(commitPush, 0, wxRIGHT, gap);
    row->Add(commit, 0);
    top->Add(row, 0, wxEXPAND | wxALL, gap);
    dlg.SetSizerAndFit(top);
    dlg.CentreOnParent();
    platform::TightenCheckList(list);  // ulangi setelah ukuran final (kolom terakhir melebar)
    commit->SetDefault();
    msg->SetFocus();

    all->Bind(wxEVT_CHECKBOX, [&](wxCommandEvent&) {
        for (unsigned i = 0; i < list->GetCount(); ++i) list->Check(i, all->GetValue());
    });
    auto accept = [&](bool push) {
        if (msg->GetValue().Strip(wxString::both).empty()) return Error(&dlg, "Tulis pesan commit dulu.");
        std::vector<unsigned> picked;
        for (unsigned i = 0; i < list->GetCount(); ++i)
            if (merging || list->IsChecked(i)) picked.push_back(i);
        if (picked.empty()) return Error(&dlg, "Pilih minimal satu file.");
        if (needIdentity &&
            (name->GetValue().Strip(wxString::both).empty() || !email->GetValue().Contains("@")))
            return Error(&dlg, "Isi nama dan email.");
        // File conflict yang masih berisi penanda <<<<<<< jangan sampai ikut ter-commit.
        wxString marked;
        for (unsigned i : picked) {
            const wxString file = root + wxFileName::GetPathSeparator() + changes[i].path;
            if (changes[i].Conflict() && wxFileName::FileExists(file) && git::FirstConflictLine(file) > 0)
                marked += "\n• " + changes[i].path;
        }
        if (!marked.empty())
            return Error(&dlg, "Masih ada bagian conflict (<<<<<<<) di:" + marked + "\n\nPerbaiki dan simpan dulu.");
        out->paths.clear();
        if (picked.size() < changes.size())
            for (unsigned i : picked) {
                out->paths.push_back(changes[i].path);
                if (!changes[i].orig.empty()) out->paths.push_back(changes[i].orig);
            }
        out->message = msg->GetValue().Strip(wxString::both);
        out->push = push;
        if (needIdentity) {
            out->name = name->GetValue().Strip(wxString::both);
            out->email = email->GetValue().Strip(wxString::both);
        }
        dlg.EndModal(wxID_OK);
    };
    commit->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { accept(false); });
    commitPush->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { accept(true); });
    return dlg.ShowModal() == wxID_OK;
}

bool ShowGitBranchDialog(wxWindow* parent, const wxString& root, const git::Head& head,
                         const std::vector<git::Branch>& branches, GitBranchChoice* out) {
    wxDialog dlg(parent, wxID_ANY, "Git — Switch Branch");
    const int gap = dlg.FromDIP(8);
    struct Item {
        wxString name;
        git::SwitchKind kind;
        bool current;
    };
    std::vector<Item> items;
    bool headListed = false;
    for (const git::Branch& b : branches)
        if (!b.remote) {
            items.push_back({b.name, git::SwitchKind::Local, b.current});
            headListed |= b.current;
        }
    if (!headListed && !head.branch.empty())  // repo baru tanpa commit: branch belum muncul di for-each-ref
        items.insert(items.begin(), Item{head.branch, git::SwitchKind::Local, true});
    for (const git::Branch& b : git::RemoteOnly(branches)) items.push_back({b.name, git::SwitchKind::TrackRemote, false});
    wxArrayString labels;
    for (const Item& it : items)
        labels.Add((it.current ? "● " : "    ") + it.name +
                   (it.kind == git::SwitchKind::TrackRemote ? wxString("   (remote)") : it.current ? wxString("   (aktif)") : wxString()));
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(Text(&dlg, "Branch aktif: " + (head.Label().empty() ? wxString("-") : head.Label())), 0,
             wxLEFT | wxRIGHT | wxTOP, gap);
    auto* list = new wxListBox(&dlg, wxID_ANY, wxDefaultPosition, dlg.FromDIP(wxSize(380, 180)), labels);
    for (size_t i = 0; i < items.size(); ++i)
        if (!items[i].current) {
            list->SetSelection(static_cast<int>(i));
            break;
        }
    top->Add(list, 1, wxEXPAND | wxALL, gap);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(Text(&dlg, "Branch baru"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap);
    auto* fresh = new wxTextCtrl(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
    fresh->SetHint("mis. fitur-login");
    auto* create = new wxButton(&dlg, wxID_ANY, "Buat && pindah");
    row->Add(fresh, 1, wxRIGHT, gap);
    row->Add(create, 0);
    top->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT, gap);
    top->Add(Text(&dlg, "Branch baru dibuat dari commit yang sedang aktif. Perubahan yang belum di-commit ikut "
                        "pindah bila tidak bentrok.",
                  dlg.FromDIP(380)),
             0, wxLEFT | wxRIGHT | wxTOP, gap);
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    auto* cancel = new wxButton(&dlg, wxID_CANCEL, "Batal");
    auto* go = new wxButton(&dlg, wxID_OK, "Pindah");
    buttons->Add(cancel, 0, wxRIGHT, gap);
    buttons->Add(go, 0);
    top->Add(buttons, 0, wxEXPAND | wxALL, gap);
    dlg.SetSizerAndFit(top);
    dlg.CentreOnParent();
    go->SetDefault();

    auto pick = [&]() {
        const int sel = list->GetSelection();
        if (sel == wxNOT_FOUND) return Error(&dlg, "Pilih branch dari daftar.");
        if (items[sel].current) return dlg.EndModal(wxID_CANCEL);
        out->name = items[sel].name;
        out->kind = items[sel].kind;
        dlg.EndModal(wxID_OK);
    };
    auto makeNew = [&]() {
        const wxString n = fresh->GetValue().Strip(wxString::both);
        if (!ValidBranchName(root, n)) return Error(&dlg, "Nama branch tidak valid (tanpa spasi, mis. fitur-login).");
        for (const Item& it : items)
            if (it.kind == git::SwitchKind::Local && it.name == n) return Error(&dlg, "Branch itu sudah ada.");
        out->name = n;
        out->kind = git::SwitchKind::Create;
        dlg.EndModal(wxID_OK);
    };
    go->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { pick(); });
    list->Bind(wxEVT_LISTBOX_DCLICK, [&](wxCommandEvent&) { pick(); });
    create->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { makeNew(); });
    fresh->Bind(wxEVT_TEXT_ENTER, [&](wxCommandEvent&) { makeNew(); });
    return dlg.ShowModal() == wxID_OK;
}

int RunGitAskpass(const wxString& promptIn) {
    wxString prompt = promptIn;
    prompt.Trim();
    platform::BringToFront();
    if (prompt.Contains("(yes/no")) {  // ssh: konfirmasi host baru
        const int r = wxMessageBox(prompt, "turboIDE — Git", wxYES_NO | wxICON_QUESTION);
        std::fputs(r == wxYES ? "yes\n" : "no\n", stdout);
        std::fflush(stdout);
        return 0;
    }
    const wxString low = prompt.Lower();
    const bool secret = low.Contains("password") || low.Contains("passphrase") || low.Contains("token") ||
                        low.Contains("pin");
    wxDialog dlg(nullptr, wxID_ANY, "turboIDE — Git");
    const int gap = dlg.FromDIP(8);
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(Text(&dlg, prompt.empty() ? wxString("Git meminta input:") : prompt, dlg.FromDIP(420)), 0,
             wxLEFT | wxRIGHT | wxTOP, gap);
    auto* field = new wxTextCtrl(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(dlg.FromDIP(420), -1),
                                 secret ? wxTE_PASSWORD : 0);
    top->Add(field, 0, wxEXPAND | wxALL, gap);
    if (low.Contains("password for 'http"))
        top->Add(Text(&dlg, "GitHub/GitLab: isi Personal Access Token, bukan password akun. Agar tidak ditanya lagi, "
                            "pasang Git Credential Manager (lihat README › Git).",
                      dlg.FromDIP(420)),
                 0, wxLEFT | wxRIGHT, gap);
    top->Add(Text(&dlg, "Jawaban langsung diteruskan ke git; turboIDE tidak menyimpannya.", dlg.FromDIP(420)), 0,
             wxLEFT | wxRIGHT | wxTOP, gap);
    top->Add(Buttons(&dlg, "OK"), 0, wxEXPAND | wxALL, gap);
    dlg.SetSizerAndFit(top);
    dlg.CentreOnScreen();
    field->SetFocus();
    if (dlg.ShowModal() != wxID_OK) return 1;
    std::fputs(field->GetValue().utf8_string().c_str(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    return 0;
}
