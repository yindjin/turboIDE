#include "ai/AiPanel.h"

#include "ai/AgentRef.h"
#include "ai/AuthStatus.h"
#include "ai/ChatBox.h"
#include "ai/LoginDialog.h"
#include "build/Toolchains.h"
#include "term/Shell.h"
#include "term/TermView.h"
#include "theme/Theme.h"
#include "util/Platform.h"

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/uri.h>
#include <wx/utils.h>

namespace {

// Judul CLI yang sedang bekerja beranimasi (◐ ◑, ⠋ ⠙ …); ditampilkan diam supaya panel tidak digambar ulang terus.
wxString StillTitle(wxString title) {
    const uint32_t c = title.empty() ? 0 : title[0].GetValue();
    if ((c >= 0x25D0 && c <= 0x25D3) || (c >= 0x2801 && c <= 0x28FF)) title[0] = wxUniChar(0x25CF);
    return title;
}

}  // namespace

AiPanel::AiPanel(wxWindow* parent, AiHost* host, bool signIn) : wxPanel(parent, wxID_ANY), m_host(host) {
    const int gap = FromDIP(6);
    const wxString providers[] = {"Claude", "Gemini", "OpenAI"};
    m_current = static_cast<int>(config::Int("ai/provider", 0)) % 3;
    m_provider = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, 3, providers);
    m_provider->SetSelection(m_current);
    m_file = new wxButton(this, wxID_ANY, "+ File", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_file->SetToolTip("Tulis rujukan ke file yang sedang dibuka di prompt agent");
    m_selection = new wxButton(this, wxID_ANY, "+ Seleksi", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_selection->SetToolTip("Tulis rujukan ke baris yang diseleksi di editor di prompt agent");
    m_login = new wxButton(this, wxID_ANY, "Login…", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_status = new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
    m_status->SetFont(theme::UiFont(-1));

    auto* head = new wxBoxSizer(wxHORIZONTAL);
    head->Add(m_provider, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, gap);
    head->Add(m_file, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, gap);
    head->Add(m_selection, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, gap);
    head->AddStretchSpacer();
    head->Add(m_login, 0, wxALIGN_CENTER_VERTICAL);
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(head, 0, wxEXPAND | wxALL, gap);
    col->Add(m_status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, gap);
    SetSizer(col);

    m_provider->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        if (!ConfirmStop("Hentikan dan pindah?")) {
            m_provider->SetSelection(m_current);
            return;
        }
        m_current = m_provider->GetSelection();
        config::SetInt("ai/provider", m_current);
        Open(false);
        FocusInput();
    });
    m_file->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Attach(false); });
    m_selection->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Attach(true); });
    m_login->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Login(); });
    Open(signIn);
    UpdateAttachLabels();
    ApplyTheme();
}

AiProvider AiPanel::Provider() const { return static_cast<AiProvider>(m_current); }

void AiPanel::Open(bool signIn) {
    const AiProvider p = Provider();
    const wxString cli = ProviderCli(p), exe = toolchains::Find(cli);
    // Tanpa pengaturan apa pun, CLI yang terpasang langsung dipakai; loginnya dipandu CLI itu sendiri.
    const bool terminal = ModeOf(p) == AiMode::Cli || (ModeOf(p) == AiMode::None && !exe.empty());
    if (m_chat) m_chat->Destroy();
    m_chat = nullptr;
    if (!terminal && m_term) {
        m_term->Destroy();
        m_term = nullptr;
    }
    m_file->Show(terminal);
    m_selection->Show(terminal);
    if (!terminal) {
        m_chat = new ChatBox(this, m_host, p);
        m_chat->onStatus = [this] { SetStatus(m_chat->Status()); };
        m_chat->onLogin = [this] { CallAfter([this] { Login(); }); };  // Login() bisa menghapus m_chat
        GetSizer()->Add(m_chat, 1, wxEXPAND);
        SetStatus(m_chat->Status());
        Layout();
        return;
    }
    if (!m_term) {
        m_term = new TermView(this);
        m_term->onTitle = [this](const wxString& title) {
            const bool own = title.empty() || title.Contains("\\cmd.exe");  // judul bawaan konsol Windows: path shell-nya
            SetStatus(own ? m_idle : StillTitle(title));
        };
        m_term->onLink = [this](const wxString& url) { OpenLink(url); };
        GetSizer()->Add(m_term, 1, wxEXPAND);
        Layout();
    }
    m_workDir = m_host->AiWorkDir();
    wxString command;
    if (exe.empty()) {
        m_idle = "⚠ " + cli + " belum terpasang. Pasang dengan: " + toolchains::InstallHint(cli);
    } else {
        // Nama polos, supaya alias dan PATH milik shell pengguna berlaku seperti di terminalnya.
        command = toolchains::Override(cli).empty() ? cli : platform::QuotePath(exe);
        const wxString login = auth::LoginArguments(p);
        if (signIn && !login.empty()) command = command + " " + login + " && " + command;
        m_idle = "● " + cli + " · " + m_workDir;
    }
    SetStatus(m_idle);
    m_term->Run(ShellCommand(command, m_workDir));
}

void AiPanel::ApplyTheme() {
    const Theme& t = theme::Current();
    theme::ApplyWindowColours(this, t.panel, t.text);
    m_status->SetForegroundColour(t.subtext);
    if (m_term) m_term->ApplyTheme();
    if (m_chat) m_chat->ApplyTheme();
    Refresh();
}

void AiPanel::FocusInput() {
    if (m_term) m_term->SetFocus();
    if (m_chat) m_chat->FocusInput();
}

void AiPanel::UpdateAttachLabels() {
    m_file->Enable(!m_host->AiActiveFileName().empty());
    m_selection->Enable(m_file->IsEnabled());
    if (m_chat) m_chat->UpdateAttachLabels();
}

void AiPanel::SetStatus(const wxString& s) {
    if (m_status->GetLabelText() == s) return;
    m_status->SetLabelText(s);
    m_status->SetToolTip(s);
}

bool AiPanel::HasSession() const { return m_term && m_term->Running(); }

bool AiPanel::ConfirmStop(const wxString& question) {
    if (!m_term || !m_term->Busy()) return true;
    return wxMessageBox(wxString(ProviderCli(Provider())) + " masih berjalan di AI box. " + question, "turboIDE",
                        wxYES_NO | wxICON_QUESTION, this) == wxYES;
}

void AiPanel::Login() {
    const AiProvider p = Provider();
    const LoginResult r = ShowLoginDialog(this, p);
    if (r == LoginResult::None) return;
    const bool sameTerminal = r == LoginResult::Changed && ModeOf(p) == AiMode::Cli && HasSession();
    if (!sameTerminal && ConfirmStop("Hentikan dan mulai ulang?")) Open(r == LoginResult::SignIn);
    FocusInput();
}

void AiPanel::Attach(bool selection) {
    int first = 0, last = 0;
    wxString path;
    // Di prompt shell kosong, teks yang ditempel akan dijalankan sebagai perintah.
    if (!m_term->Busy()) return m_host->AiNotify(wxString(ProviderCli(Provider())) + " belum berjalan di AI box");
    if (selection && !m_host->AiSelectedLines(&first, &last)) return m_host->AiNotify("Tidak ada teks yang diseleksi di editor");
    if (!m_host->AiSaveActiveFile(&path)) return;
    if (path.empty())  // tab yang belum pernah disimpan: kirim teksnya
        m_term->Paste(wxString::FromUTF8(selection ? m_host->AiSelection() : m_host->AiActiveFileText(100 * 1024, nullptr)));
    else
        m_term->Paste(AgentReference(Provider(), path, m_workDir, first, last) + " ");
    m_term->SetFocus();
}

void AiPanel::OpenLink(const wxString& url) {
    if (url.StartsWith("http://") || url.StartsWith("https://") || url.StartsWith("mailto:")) {
        wxLaunchDefaultBrowser(url);
    } else if (url.StartsWith("file://")) {  // file://<nama komputer>/path#L12
        const wxString path = wxURI::Unescape(url.Mid(7).BeforeFirst('#'));
        long line = 0;
        url.AfterFirst('#').AfterFirst('L').BeforeFirst('-').ToLong(&line);
#ifdef __WXMSW__
        m_host->AiOpenFile(path.AfterFirst('/'), static_cast<int>(line));
#else
        m_host->AiOpenFile("/" + path.AfterFirst('/'), static_cast<int>(line));
#endif
    }
}
