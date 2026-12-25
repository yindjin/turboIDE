#include "ai/LoginDialog.h"

#include "ai/ApiBackend.h"
#include "ai/AuthStatus.h"
#include "build/Toolchains.h"
#include "ui/Label.h"
#include "util/Secrets.h"

#include <wx/button.h>
#include <wx/clipbrd.h>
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

const char* AccountName(AiProvider p) {
    switch (p) {
        case AiProvider::Claude: return "claude.ai";
        case AiProvider::OpenAI: return "ChatGPT";
        case AiProvider::Gemini: return "Google";
    }
    return "";
}

wxString AccountHint(AiProvider p) {
    switch (p) {
        case AiProvider::Claude:
            return "Untuk langganan Claude Pro/Max. Claude Code berjalan di AI box persis seperti di terminal; tombol "
                   "Login membuka halaman claude.ai di browser.";
        case AiProvider::OpenAI:
            return "Untuk langganan ChatGPT Plus/Pro. Codex berjalan di AI box persis seperti di terminal; tombol Login "
                   "membuka halaman Sign in with ChatGPT di browser.";
        case AiProvider::Gemini:
            return "Untuk akun Google. Gemini CLI berjalan di AI box persis seperti di terminal; pilih 'Login with "
                   "Google' saat ia menanyakannya.";
    }
    return "";
}

class LoginDialog : public wxDialog {
public:
    LoginDialog(wxWindow* parent, AiProvider p)
        : wxDialog(parent, wxID_ANY, wxString("Login — ") + ProviderName(p)), m_p(p), m_alive(std::make_shared<bool>(true)) {
        const int gap = FromDIP(8);
        const int wrap = FromDIP(470);
        auto* top = new wxBoxSizer(wxVERTICAL);
        auto text = [&](wxWindow* parentWin, const wxString& s) {
            auto* t = new wxStaticText(parentWin, wxID_ANY, NoMnemonic(s));
            t->Wrap(wrap);
            return t;
        };

        // ① Akun langganan: login di browser lewat CLI resmi vendor, tanpa API key.
        const wxString cli = ProviderCli(p);
        m_cliExe = toolchains::Find(cli);
        auto* accBox = new wxStaticBoxSizer(wxVERTICAL, this, "Akun langganan — tanpa API key (paling mudah)");
        wxWindow* accParent = accBox->GetStaticBox();
        accBox->Add(text(accParent, AccountHint(p)), 0, wxALL, gap / 2);
        auto* accRow = new wxBoxSizer(wxHORIZONTAL);
        auto* login = new wxButton(accParent, wxID_ANY, NoMnemonic(wxString("Login dengan ") + AccountName(p)));
        m_useAccount = new wxButton(accParent, wxID_ANY, "Pakai akun ini");
        login->Enable(!m_cliExe.empty());
        m_useAccount->Enable(!m_cliExe.empty());
        accRow->Add(login, 0, wxRIGHT, gap);
        accRow->Add(m_useAccount, 0);
        accBox->Add(accRow, 0, wxALL, gap / 2);
        m_accStatus = new wxStaticText(accParent, wxID_ANY, wxEmptyString);
        accBox->Add(m_accStatus, 0, wxALL, gap / 2);
        accBox->Add(text(accParent, m_cliExe.empty() ? "Perlu CLI resmi '" + cli + "'. Install: " + toolchains::InstallHint(cli)
                                                     : "CLI: " + m_cliExe),
                    0, wxALL, gap / 2);
        accBox->Add(text(accParent, "Token akun disimpan oleh CLI resmi itu sendiri; turboIDE tidak membaca, menyalin, "
                                    "atau menyimpannya. Logout akun: ketik /logout (claude) atau codex logout."),
                    0, wxALL, gap / 2);
        top->Add(accBox, 0, wxEXPAND | wxALL, gap);

        // ② API key: buka halaman key di browser, key yang disalin terisi otomatis.
        auto* apiBox = new wxStaticBoxSizer(wxVERTICAL, this, "API key — bayar per pemakaian");
        wxWindow* apiParent = apiBox->GetStaticBox();
        apiBox->Add(text(apiParent, "Klik 'Buat API key…', buat key di browser lalu salin (Copy). Saat Anda kembali ke "
                                    "jendela ini, key dari clipboard terisi dan divalidasi otomatis. Key disimpan di "
                                    "keychain OS."),
                    0, wxALL, gap / 2);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        auto* getKey = new wxButton(apiParent, wxID_ANY, "Buat API key…");
        m_key = new wxTextCtrl(apiParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(220), -1),
                               wxTE_PASSWORD | wxTE_PROCESS_ENTER);
        m_key->SetHint("atau tempel API key di sini");
        auto* save = new wxButton(apiParent, wxID_ANY, "Validasi && simpan");
        row->Add(getKey, 0, wxRIGHT, gap);
        row->Add(m_key, 1, wxRIGHT, gap);
        row->Add(save, 0);
        apiBox->Add(row, 0, wxEXPAND | wxALL, gap / 2);
        m_apiStatus = new wxStaticText(apiParent, wxID_ANY, wxEmptyString);
        m_apiStatus->Hide();  // muncul bila ada pesan; tanpa ruang kosong di bawah kolom key
        apiBox->Add(m_apiStatus, 0, wxALL, gap / 2);
        top->Add(apiBox, 0, wxEXPAND | wxLEFT | wxRIGHT, gap);

        AiMode mode = ModeOf(p);
        wxString now = mode == AiMode::ApiKey ? wxString("API key") : m_cliExe.empty() ? wxString("belum diatur") : cli + " (akun)";
        auto* bottom = new wxBoxSizer(wxHORIZONTAL);
        auto* forget = new wxButton(this, wxID_ANY, "Hapus API key");
        forget->Enable(mode == AiMode::ApiKey);
        bottom->Add(new wxStaticText(this, wxID_ANY, NoMnemonic("Mode aktif: " + now)), 1, wxALIGN_CENTER_VERTICAL);
        bottom->Add(forget, 0, wxRIGHT, gap);
        bottom->Add(new wxButton(this, wxID_CANCEL, "Tutup"), 0);
        top->Add(bottom, 0, wxEXPAND | wxALL, gap);
        SetSizerAndFit(top);
        CentreOnParent();

        Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& e) {
            e.Skip();
            if (e.GetActive() && m_waitingKey) CallAfter([this] { TryClipboardKey(); });  // kembali dari browser
        });
        save->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ValidateKey(); });
        m_key->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { ValidateKey(); });
        getKey->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            m_key->Clear();
            m_waitingKey = wxLaunchDefaultBrowser(auth::ApiKeyUrl(m_p));
            // Kedua cabang wxString: MSVC menolak ternary literal vs wxString (C2445, ambigu).
            SetApiStatus(m_waitingKey ? wxString("Halaman API key terbuka di browser — salin key-nya, lalu kembali ke sini.")
                                      : wxString("Gagal membuka browser. Buka manual: ") + auth::ApiKeyUrl(m_p));
        });
        login->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            result = LoginResult::SignIn;
            UseCli();
        });
        m_useAccount->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { UseCli(); });
        forget->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            ApiBackend::ForgetApiKey(m_p);
            SetModeOf(m_p, AiMode::None);
            EndModal(wxID_OK);
        });

        if (m_cliExe.empty()) SetAccountStatus("CLI belum terpasang.");
        else {
            SetAccountStatus("Memeriksa status login…");
            Probe();
        }
    }
    ~LoginDialog() override { *m_alive = false; }

    LoginResult result = LoginResult::Changed;  // bila ditutup dengan wxID_OK

private:
    void UseCli() {
        SetModeOf(m_p, AiMode::Cli);
        EndModal(wxID_OK);
    }

    void Probe() {
        std::weak_ptr<bool> alive = m_alive;
        auth::Probe(m_p, [this, alive](int state, const wxString& detail) {
            if (alive.expired() || !*alive.lock()) return;
            OnProbe(state, detail);
        });
    }

    void OnProbe(int state, const wxString& detail) {
        m_useAccount->Enable(state != auth::LoggedOut);
        if (state == auth::LoggedIn)
            SetAccountStatus("✔ Sudah login" + (detail.empty() ? wxString() : " (" + detail + ")") +
                             " — klik 'Pakai akun ini'.");
        else if (state == auth::LoggedOut)
            SetAccountStatus(wxString("Belum login — klik 'Login dengan ") + AccountName(m_p) + "'.");
        else
            SetAccountStatus("Klik 'Pakai akun ini'; bila belum login, CLI-nya yang akan memandu.");
    }

    // Dipanggil saat jendela aktif lagi setelah user membuka halaman API key.
    void TryClipboardKey() {
        if (!m_waitingKey || !m_key->IsEmpty()) return;
        wxString clip;
        if (wxTheClipboard->Open()) {
            wxTextDataObject data;
            if (wxTheClipboard->IsSupported(wxDF_UNICODETEXT) && wxTheClipboard->GetData(data)) clip = data.GetText();
            wxTheClipboard->Close();
        }
        clip.Trim().Trim(false);
        if (!auth::LooksLikeApiKey(m_p, clip)) return;  // isi clipboard lain diabaikan, tidak disimpan
        m_waitingKey = false;
        m_key->SetValue(clip);
        ValidateKey();
    }

    void SetAccountStatus(const wxString& s) {
        m_accStatus->SetLabelText(s);
        m_accStatus->Wrap(FromDIP(470));
        Layout();
        Fit();
    }

    void SetApiStatus(const wxString& s) {
        m_apiStatus->SetLabelText(s);
        m_apiStatus->Wrap(FromDIP(470));
        m_apiStatus->Show(!s.empty());
        Layout();
        Fit();
    }

    void ValidateKey() {
        wxString key = m_key->GetValue().Strip(wxString::both);
        if (key.empty()) return;
        SetApiStatus("Memvalidasi…");
        std::weak_ptr<bool> alive = m_alive;
        ApiBackend::ListModels(m_p, key, [this, alive, key](bool ok, const std::vector<wxString>& models, const wxString& err) {
            if (alive.expired() || !*alive.lock()) return;
            if (!ok) {
                SetApiStatus("✗ " + err);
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
    wxString m_cliExe;
    bool m_waitingKey = false;
    wxButton* m_useAccount;
    wxStaticText* m_accStatus;
    wxTextCtrl* m_key;
    wxStaticText* m_apiStatus;
};

}  // namespace

LoginResult ShowLoginDialog(wxWindow* parent, AiProvider p) {
    LoginDialog dlg(parent, p);
    return dlg.ShowModal() == wxID_OK ? dlg.result : LoginResult::None;
}
