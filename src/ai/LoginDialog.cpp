#include "ai/LoginDialog.h"

#include "ai/ApiBackend.h"
#include "ai/CliBackend.h"
#include "build/Toolchains.h"
#include "util/Platform.h"
#include "ui/Label.h"
#include "util/Secrets.h"

#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

#include <memory>
#include <vector>

namespace {

const char* KeyHint(AiProvider p) {
    switch (p) {
        case AiProvider::Claude: return "Buat key di console.anthropic.com → API Keys.";
        case AiProvider::OpenAI: return "Buat key di platform.openai.com/api-keys.";
        case AiProvider::Gemini: return "Buat key di aistudio.google.com/apikey.";
    }
    return "";
}

const char* CliHint(AiProvider p) {
    switch (p) {
        case AiProvider::Claude:
            return "Claude Pro/Max lewat Claude Code. Di terminal yang terbuka, ketik /login lalu ikuti browser.";
        case AiProvider::OpenAI:
            return "ChatGPT Plus/Pro lewat Codex CLI ('codex login' → Sign in with ChatGPT di browser).";
        case AiProvider::Gemini:
            return "Akun Google lewat Gemini CLI. Pilih 'Login with Google' saat diminta.";
    }
    return "";
}

class LoginDialog : public wxDialog {
public:
    LoginDialog(wxWindow* parent, AiProvider p)
        : wxDialog(parent, wxID_ANY, wxString("Login — ") + ProviderName(p)), m_p(p), m_alive(std::make_shared<bool>(true)) {
        const int gap = FromDIP(8);
        auto* top = new wxBoxSizer(wxVERTICAL);

        auto* apiBox = new wxStaticBoxSizer(wxVERTICAL, this, "API key (bayar per pemakaian)");
        apiBox->Add(new wxStaticText(apiBox->GetStaticBox(), wxID_ANY,
                                     NoMnemonic(wxString(KeyHint(p)) + " Key disimpan di keychain OS.")),
                    0, wxALL, gap / 2);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        m_key = new wxTextCtrl(apiBox->GetStaticBox(), wxID_ANY, wxEmptyString, wxDefaultPosition,
                               wxSize(FromDIP(300), -1), wxTE_PASSWORD | wxTE_PROCESS_ENTER);
        m_key->SetHint("tempel API key di sini");
        auto* save = new wxButton(apiBox->GetStaticBox(), wxID_ANY, "Validasi && simpan");
        row->Add(m_key, 1, wxRIGHT, gap);
        row->Add(save, 0);
        apiBox->Add(row, 0, wxEXPAND | wxALL, gap / 2);
        m_apiStatus = new wxStaticText(apiBox->GetStaticBox(), wxID_ANY, wxEmptyString);
        apiBox->Add(m_apiStatus, 0, wxALL, gap / 2);
        top->Add(apiBox, 0, wxEXPAND | wxALL, gap);

        const wxString cli = ProviderCli(p);
        const wxString exe = toolchains::Find(cli);
        auto* cliBox = new wxStaticBoxSizer(wxVERTICAL, this, NoMnemonic("Akun langganan via CLI resmi (" + cli + ")"));
        cliBox->Add(new wxStaticText(cliBox->GetStaticBox(), wxID_ANY, NoMnemonic(CliHint(p))), 0, wxALL, gap / 2);
        cliBox->Add(new wxStaticText(cliBox->GetStaticBox(), wxID_ANY,
                                     NoMnemonic(exe.empty() ? "Belum terpasang. Install: " + toolchains::InstallHint(cli)
                                                            : "Terdeteksi: " + exe)),
                    0, wxALL, gap / 2);
        auto* row2 = new wxBoxSizer(wxHORIZONTAL);
        auto* term = new wxButton(cliBox->GetStaticBox(), wxID_ANY, "Buka terminal untuk login");
        auto* useCli = new wxButton(cliBox->GetStaticBox(), wxID_ANY, "Pakai mode CLI");
        term->Enable(!exe.empty());
        useCli->Enable(!exe.empty());
        row2->Add(term, 0, wxRIGHT, gap);
        row2->Add(useCli, 0);
        cliBox->Add(row2, 0, wxALL, gap / 2);
        cliBox->Add(new wxStaticText(cliBox->GetStaticBox(), wxID_ANY,
                                     NoMnemonic("turboIDE tidak pernah menyentuh token akun — login & logout dikerjakan CLI-nya.")),
                    0, wxALL, gap / 2);
        top->Add(cliBox, 0, wxEXPAND | wxLEFT | wxRIGHT, gap);

        AiMode mode = ModeOf(p);
        wxString now = mode == AiMode::ApiKey ? "API key" : mode == AiMode::Cli ? "CLI resmi" : "belum login";
        auto* bottom = new wxBoxSizer(wxHORIZONTAL);
        auto* logout = new wxButton(this, wxID_ANY, "Logout");
        logout->Enable(mode != AiMode::None);
        bottom->Add(new wxStaticText(this, wxID_ANY, NoMnemonic("Mode aktif: " + now)), 1, wxALIGN_CENTER_VERTICAL);
        bottom->Add(logout, 0, wxRIGHT, gap);
        bottom->Add(new wxButton(this, wxID_CANCEL, "Tutup"), 0);
        top->Add(bottom, 0, wxEXPAND | wxALL, gap);
        SetSizerAndFit(top);
        CentreOnParent();

        save->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ValidateKey(); });
        m_key->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { ValidateKey(); });
        term->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            wxString err;
            if (!platform::OpenTerminalWith(CliBackend::LoginCommand(m_p), wxGetHomeDir(), &err))
                wxMessageBox(err, "turboIDE", wxICON_ERROR, this);
        });
        useCli->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            SetModeOf(m_p, AiMode::Cli);
            EndModal(wxID_OK);
        });
        logout->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            ApiBackend::ForgetApiKey(m_p);
            SetModeOf(m_p, AiMode::None);
            EndModal(wxID_OK);
        });
    }
    ~LoginDialog() override { *m_alive = false; }

private:
    void ValidateKey() {
        wxString key = m_key->GetValue().Strip(wxString::both);
        if (key.empty()) return;
        m_apiStatus->SetLabelText("Memvalidasi…");
        std::weak_ptr<bool> alive = m_alive;
        ApiBackend::ListModels(m_p, key, [this, alive, key](bool ok, const std::vector<wxString>& models, const wxString& err) {
            if (alive.expired() || !*alive.lock()) return;
            if (!ok) {
                m_apiStatus->SetLabelText("✗ " + err);
                Layout();
                Fit();
                return;
            }
            bool stored = ApiBackend::StoreApiKey(m_p, key);
            wxString list;
            for (const wxString& m : models) list += (list.empty() ? "" : ",") + m;
            config::Set(wxString("ai/") + ProviderKey(m_p) + "/models", list);
            SetModeOf(m_p, AiMode::ApiKey);
            if (!stored)
                wxMessageBox("Keychain OS tidak tersedia — key hanya dipakai selama sesi ini.", "turboIDE",
                             wxICON_INFORMATION, this);
            EndModal(wxID_OK);
        });
    }

    AiProvider m_p;
    std::shared_ptr<bool> m_alive;
    wxTextCtrl* m_key;
    wxStaticText* m_apiStatus;
};

}  // namespace

bool ShowLoginDialog(wxWindow* parent, AiProvider p) {
    LoginDialog dlg(parent, p);
    return dlg.ShowModal() == wxID_OK;
}
