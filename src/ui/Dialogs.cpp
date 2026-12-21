#include "ui/Dialogs.h"

#include "build/Toolchains.h"
#include "theme/Theme.h"
#include "util/Config.h"
#include "util/Secrets.h"
#include "ui/Label.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/fontpicker.h>
#include <wx/notebook.h>
#include <wx/panel.h>
#include <wx/radiobox.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <algorithm>
#include <vector>
#include <utility>

SettingsResult ShowSettingsDialog(wxWindow* parent) {
    SettingsResult res;
    wxDialog dlg(parent, wxID_ANY, "Settings", wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    auto* book = new wxNotebook(&dlg, wxID_ANY);
    const int gap = dlg.FromDIP(8);

    auto* ed = new wxPanel(book);
    auto* edSizer = new wxBoxSizer(wxVERTICAL);
    auto* fontRow = new wxBoxSizer(wxHORIZONTAL);
    fontRow->Add(new wxStaticText(ed, wxID_ANY, "Font editor:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap);
    auto* font = new wxFontPickerCtrl(ed, wxID_ANY, theme::EditorFont());
    fontRow->Add(font, 1);
    edSizer->Add(fontRow, 0, wxEXPAND | wxALL, gap);
    const wxString themes[] = {"Dark (Catppuccin Mocha)", "White"};
    auto* themeBox = new wxRadioBox(ed, wxID_ANY, "Tema", wxDefaultPosition, wxDefaultSize, 2, themes, 1);
    themeBox->SetSelection(theme::IsDark() ? 0 : 1);
    edSizer->Add(themeBox, 0, wxEXPAND | wxALL, gap);
    ed->SetSizer(edSizer);
    book->AddPage(ed, "Editor");

    auto* tools = new wxScrolledWindow(book);
    tools->SetScrollRate(0, dlg.FromDIP(10));
    auto* grid = new wxFlexGridSizer(3, gap / 2, gap);
    grid->AddGrowableCol(1);
    std::vector<std::pair<wxString, wxTextCtrl*>> fields;
    for (const toolchains::Tool& t : toolchains::Known()) {
        grid->Add(new wxStaticText(tools, wxID_ANY, NoMnemonic(t.label)), 0, wxALIGN_CENTER_VERTICAL);
        auto* tc = new wxTextCtrl(tools, wxID_ANY, toolchains::Override(t.key));
        wxString found = toolchains::Find(t.key);
        tc->SetHint(found.empty() ? wxString("tidak ditemukan — isi path manual") : found);
        grid->Add(tc, 1, wxEXPAND);
        auto* browse = new wxButton(tools, wxID_ANY, "…", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
        browse->Bind(wxEVT_BUTTON, [tc, &dlg](wxCommandEvent&) {
            wxFileDialog fd(&dlg, "Pilih executable", wxEmptyString, wxEmptyString, wxFileSelectorDefaultWildcardStr,
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);
            if (fd.ShowModal() == wxID_OK) tc->SetValue(fd.GetPath());
        });
        grid->Add(browse, 0, wxALIGN_CENTER_VERTICAL);
        fields.push_back({t.key, tc});
    }
    auto* toolsSizer = new wxBoxSizer(wxVERTICAL);
    toolsSizer->Add(new wxStaticText(tools, wxID_ANY,
                                     NoMnemonic("Kosongkan untuk deteksi otomatis dari PATH. Abu-abu = path yang terdeteksi.")),
                    0, wxALL, gap);
    toolsSizer->Add(grid, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, gap);
    tools->SetSizer(toolsSizer);
    book->AddPage(tools, "Tools");

    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(book, 1, wxEXPAND | wxALL, gap);
    top->Add(dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, gap);
    dlg.SetSizer(top);
    dlg.SetSize(dlg.FromDIP(wxSize(680, 560)));
    dlg.CentreOnParent();
    if (dlg.ShowModal() != wxID_OK) return res;

    res.accepted = true;
    wxFont f = font->GetSelectedFont();
    wxFont cur = theme::EditorFont();
    if (f.IsOk() && (f.GetFaceName() != cur.GetFaceName() || f.GetPointSize() != cur.GetPointSize())) {
        theme::SetEditorFont(f);
        res.fontChanged = true;
    }
    res.dark = themeBox->GetSelection() == 0;
    res.themeChanged = res.dark != theme::IsDark();
    for (auto& kv : fields) {
        wxString v = kv.second->GetValue();
        v.Trim().Trim(false);
        if (v != toolchains::Override(kv.first)) toolchains::SetOverride(kv.first, v);
    }
    config::Flush();
    return res;
}

namespace {

struct ConnFields {
    wxTextCtrl *host, *port, *user, *pass, *db;
    wxChoice* ssl;
    wxTextCtrl *ca, *cert, *key;
    wxCheckBox* ssh;
    wxTextCtrl *sshHost, *sshPort, *sshUser, *sshKey;
};

ConnFields AddConnPage(wxNotebook* book, ProjectSettings* ps, LangId dialect, bool select) {
    auto* p = new wxPanel(book);
    const int gap = p->FromDIP(8);
    const bool pg = dialect == LangId::PostgreSQL;
    const SqlConn& c = ps->Conn(dialect);
    wxString pw;
    secrets::Load(ps->SecretService(dialect), &pw);
    auto label = [p](wxWindow* parent, const wxString& s, int wrap = 0) {
        auto* t = new wxStaticText(parent ? parent : p, wxID_ANY, NoMnemonic(s));
        if (wrap > 0) t->Wrap(wrap);
        return t;
    };
    auto row = [&](wxWindow* parent, wxFlexGridSizer* g, const wxString& name, const wxString& value, long style = 0) {
        g->Add(label(parent, name), 0, wxALIGN_CENTER_VERTICAL);
        auto* t = new wxTextCtrl(parent, wxID_ANY, value, wxDefaultPosition, wxDefaultSize, style);
        g->Add(t, 1, wxEXPAND);
        return t;
    };
    // Path file + tombol "Pilih…". Hanya path yang disimpan; isi file tidak disalin.
    auto fileRow = [&](wxWindow* parent, wxFlexGridSizer* g, const wxString& name, const wxString& value) {
        g->Add(label(parent, name), 0, wxALIGN_CENTER_VERTICAL);
        auto* line = new wxBoxSizer(wxHORIZONTAL);
        auto* t = new wxTextCtrl(parent, wxID_ANY, value);
        auto* pick = new wxButton(parent, wxID_ANY, "Pilih…");
        line->Add(t, 1, wxRIGHT, gap / 2);
        line->Add(pick, 0);
        g->Add(line, 1, wxEXPAND);
        pick->Bind(wxEVT_BUTTON, [t, parent, name](wxCommandEvent&) {
            const wxString f = wxFileSelector("Pilih file " + name, wxFileName(t->GetValue()).GetPath(), wxEmptyString,
                                              wxEmptyString, wxFileSelectorDefaultWildcardStr,
                                              wxFD_OPEN | wxFD_FILE_MUST_EXIST, parent);
            if (!f.empty()) t->SetValue(f);
        });
        return t;
    };
    auto grid = [gap] {
        auto* g = new wxFlexGridSizer(2, gap, gap);
        g->AddGrowableCol(1);
        return g;
    };
    ConnFields f;
    // Dua kolom (server + SSL | SSH) supaya dialog tetap muat di layar 1366×768.
    auto* top = new wxBoxSizer(wxHORIZONTAL);
    auto* left = new wxBoxSizer(wxVERTICAL);
    auto* right = new wxBoxSizer(wxVERTICAL);

    auto* server = new wxStaticBoxSizer(wxVERTICAL, p, "Server database");
    wxWindow* sp = server->GetStaticBox();
    auto* g = grid();
    f.host = row(sp, g, "Host", c.host);
    f.port = row(sp, g, "Port", c.port);
    f.user = row(sp, g, "User", c.user);
    f.pass = row(sp, g, "Password", pw, wxTE_PASSWORD);
    f.db = row(sp, g, "Database", c.database);
    server->Add(g, 0, wxEXPAND | wxALL, gap / 2);
    left->Add(server, 0, wxEXPAND | wxALL, gap);

    auto* sslBox = new wxStaticBoxSizer(wxVERTICAL, p, "SSL / TLS");
    wxWindow* lp = sslBox->GetStaticBox();
    auto* gs = grid();
    gs->Add(label(lp, "Mode"), 0, wxALIGN_CENTER_VERTICAL);
    const wxString modes[] = {"Mati", "Wajib (tanpa verifikasi sertifikat)", "Verifikasi CA", "Verifikasi CA + nama host"};
    f.ssl = new wxChoice(lp, wxID_ANY, wxDefaultPosition, wxDefaultSize, 4, modes);
    f.ssl->SetSelection(static_cast<int>(c.ssl));
    gs->Add(f.ssl, 1, wxEXPAND);
    f.ca = fileRow(lp, gs, "CA", c.sslCa);
    f.cert = fileRow(lp, gs, "Cert klien", c.sslCert);
    f.key = fileRow(lp, gs, "Key klien", c.sslKey);
    sslBox->Add(gs, 0, wxEXPAND | wxALL, gap / 2);
    sslBox->Add(label(lp, pg ? "Cert & key klien opsional (untuk login pakai sertifikat)."
                             : "Cert & key klien opsional (untuk login pakai sertifikat). Klien MariaDB: verifikasi "
                               "selalu ikut mencocokkan nama host.",
                      p->FromDIP(400)),
                0, wxLEFT | wxRIGHT | wxBOTTOM, gap / 2);
    left->Add(sslBox, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, gap);

    auto* sshBox = new wxStaticBoxSizer(wxVERTICAL, p, "SSH tunnel");
    wxWindow* hp = sshBox->GetStaticBox();
    f.ssh = new wxCheckBox(hp, wxID_ANY, "Sambung lewat SSH tunnel");
    f.ssh->SetValue(c.ssh);
    sshBox->Add(f.ssh, 0, wxALL, gap / 2);
    auto* gh = grid();
    f.sshHost = row(hp, gh, "Server SSH", c.sshHost);
    f.sshHost->SetHint("bastion.example.com");
    f.sshPort = row(hp, gh, "Port SSH", c.sshPort);
    f.sshUser = row(hp, gh, "User SSH", c.sshUser);
    f.sshKey = fileRow(hp, gh, "Key SSH", c.sshKey);
    f.sshKey->SetHint("opsional — tanpa key: ssh-agent / password");
    sshBox->Add(gh, 0, wxEXPAND | wxALL, gap / 2);
    sshBox->Add(label(hp, "Dengan tunnel, Host & Port di atas adalah alamat database dilihat dari server SSH "
                          "(sering 127.0.0.1). Passphrase key / password SSH ditanyakan saat tunnel dibuka dan "
                          "tidak disimpan.",
                      p->FromDIP(360)),
                0, wxLEFT | wxRIGHT | wxBOTTOM, gap / 2);
    right->Add(sshBox, 0, wxEXPAND | wxTOP | wxRIGHT | wxBOTTOM, gap);
    top->Add(left, 1, wxEXPAND);
    top->Add(right, 1, wxEXPAND);
    p->SetSizer(top);

    // Kolom SSL/SSH hanya aktif bila bagiannya dinyalakan.
    auto sync = [f] {
        const bool ssl = f.ssl->GetSelection() > 0, ssh = f.ssh->GetValue();
        for (wxWindow* w : {static_cast<wxWindow*>(f.ca), static_cast<wxWindow*>(f.cert), static_cast<wxWindow*>(f.key)})
            w->Enable(ssl);
        for (wxWindow* w : {f.sshHost, f.sshPort, f.sshUser, f.sshKey}) w->Enable(ssh);
    };
    f.ssl->Bind(wxEVT_CHOICE, [sync](wxCommandEvent&) { sync(); });
    f.ssh->Bind(wxEVT_CHECKBOX, [sync](wxCommandEvent&) { sync(); });
    sync();
    book->AddPage(p, pg ? "PostgreSQL" : "MySQL", select);
    return f;
}

void SaveConn(ProjectSettings* ps, LangId dialect, const ConnFields& f) {
    SqlConn& c = ps->Conn(dialect);
    auto v = [](wxTextCtrl* t) { return t->GetValue().Strip(wxString::both); };
    c.host = v(f.host);
    c.port = v(f.port);
    c.user = v(f.user);
    c.database = v(f.db);
    c.ssl = static_cast<SslMode>(std::max(0, f.ssl->GetSelection()));
    c.sslCa = v(f.ca);
    c.sslCert = v(f.cert);
    c.sslKey = v(f.key);
    c.ssh = f.ssh->GetValue();
    c.sshHost = v(f.sshHost);
    c.sshPort = v(f.sshPort).empty() ? wxString("22") : v(f.sshPort);
    c.sshUser = v(f.sshUser);
    c.sshKey = v(f.sshKey);
    const wxString service = ps->SecretService(dialect);
    if (f.pass->GetValue().empty()) secrets::Delete(service);
    else secrets::Save(service, c.user.empty() ? wxString("user") : c.user, f.pass->GetValue());
}

}  // namespace

bool ShowSqlDialog(wxWindow* parent, ProjectSettings* ps, LangId focus) {
    wxDialog dlg(parent, wxID_ANY, "Koneksi database", wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    const int gap = dlg.FromDIP(8);
    auto* book = new wxNotebook(&dlg, wxID_ANY);
    ConnFields my = AddConnPage(book, ps, LangId::MySQL, focus != LangId::PostgreSQL);
    ConnFields pg = AddConnPage(book, ps, LangId::PostgreSQL, focus == LangId::PostgreSQL);
    const wxString dialects[] = {"MySQL", "PostgreSQL"};
    auto* def = new wxRadioBox(&dlg, wxID_ANY, "Dialek default untuk file .sql", wxDefaultPosition, wxDefaultSize, 2,
                               dialects, 2);
    def->SetSelection(ps->sqlDefault == LangId::PostgreSQL ? 1 : 0);
    wxString why;
    wxString note = secrets::Available(&why)
                        ? wxString("Password disimpan di keychain OS, tidak pernah ditulis ke file konfigurasi.")
                        : "Keychain tidak tersedia (" + why + "): password tidak bisa disimpan.";
    auto* top = new wxBoxSizer(wxVERTICAL);
    top->Add(new wxStaticText(&dlg, wxID_ANY, NoMnemonic(ps->dir.empty() ? wxString("Proyek: (tanpa folder)") : "Proyek: " + ps->dir)),
             0, wxALL, gap);
    top->Add(book, 1, wxEXPAND | wxLEFT | wxRIGHT, gap);
    top->Add(def, 0, wxEXPAND | wxALL, gap);
    top->Add(new wxStaticText(&dlg, wxID_ANY, NoMnemonic(note)), 0, wxLEFT | wxRIGHT, gap);
    top->Add(dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, gap);
    // Notebook macOS menghitung tinggi tab kurang: pakai ukuran halaman terbesar + tab.
    wxSize pageBest;
    for (size_t i = 0; i < book->GetPageCount(); ++i) pageBest.IncTo(book->GetPage(i)->GetBestSize());
    book->SetMinSize(book->CalcSizeFromPage(pageBest));
    if (auto* ok = wxDynamicCast(dlg.FindWindow(wxID_OK), wxButton)) ok->SetLabel("Simpan");
    if (auto* cancel = wxDynamicCast(dlg.FindWindow(wxID_CANCEL), wxButton)) cancel->SetLabel("Batal");
    dlg.SetSizerAndFit(top);
    dlg.CentreOnParent();
    dlg.Bind(wxEVT_BUTTON, [&](wxCommandEvent& e) {
        for (const ConnFields* f : {&my, &pg})
            if (f->ssh->GetValue() && f->sshHost->GetValue().Strip(wxString::both).empty()) {
                wxMessageBox("SSH tunnel aktif: isi Server SSH.", "turboIDE", wxICON_WARNING, &dlg);
                return;
            }
        e.Skip();
    }, wxID_OK);
    if (dlg.ShowModal() != wxID_OK) return false;
    SaveConn(ps, LangId::MySQL, my);
    SaveConn(ps, LangId::PostgreSQL, pg);
    ps->sqlDefault = def->GetSelection() == 1 ? LangId::PostgreSQL : LangId::MySQL;
    ps->Save();
    return true;
}
