#include "ui/Dialogs.h"

#include "build/Toolchains.h"
#include "theme/Theme.h"
#include "util/Config.h"
#include "util/Secrets.h"
#include "ui/Label.h"

#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/filedlg.h>
#include <wx/fontpicker.h>
#include <wx/notebook.h>
#include <wx/panel.h>
#include <wx/radiobox.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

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
};

ConnFields AddConnPage(wxNotebook* book, ProjectSettings* ps, LangId dialect, bool select) {
    auto* p = new wxPanel(book);
    const int gap = p->FromDIP(8);
    auto* g = new wxFlexGridSizer(2, gap, gap);
    g->AddGrowableCol(1);
    const SqlConn& c = ps->Conn(dialect);
    wxString pw;
    secrets::Load(ps->SecretService(dialect), &pw);
    auto row = [&](const wxString& label, const wxString& value, long style = 0) {
        g->Add(new wxStaticText(p, wxID_ANY, NoMnemonic(label)), 0, wxALIGN_CENTER_VERTICAL);
        auto* t = new wxTextCtrl(p, wxID_ANY, value, wxDefaultPosition, wxDefaultSize, style);
        g->Add(t, 1, wxEXPAND);
        return t;
    };
    ConnFields f;
    f.host = row("Host", c.host);
    f.port = row("Port", c.port);
    f.user = row("User", c.user);
    f.pass = row("Password", pw, wxTE_PASSWORD);
    f.db = row("Database", c.database);
    auto* s = new wxBoxSizer(wxVERTICAL);
    s->Add(g, 0, wxEXPAND | wxALL, gap);
    p->SetSizer(s);
    book->AddPage(p, dialect == LangId::PostgreSQL ? "PostgreSQL" : "MySQL", select);
    return f;
}

void SaveConn(ProjectSettings* ps, LangId dialect, const ConnFields& f) {
    SqlConn& c = ps->Conn(dialect);
    c.host = f.host->GetValue().Strip(wxString::both);
    c.port = f.port->GetValue().Strip(wxString::both);
    c.user = f.user->GetValue().Strip(wxString::both);
    c.database = f.db->GetValue().Strip(wxString::both);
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
    dlg.SetSizer(top);
    dlg.SetSize(dlg.FromDIP(wxSize(520, 460)));
    dlg.CentreOnParent();
    if (dlg.ShowModal() != wxID_OK) return false;
    SaveConn(ps, LangId::MySQL, my);
    SaveConn(ps, LangId::PostgreSQL, pg);
    ps->sqlDefault = def->GetSelection() == 1 ? LangId::PostgreSQL : LangId::MySQL;
    ps->Save();
    return true;
}
