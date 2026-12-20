#include "ai/AiPanel.h"

#include "ai/ApiBackend.h"
#include "ai/ChatView.h"
#include "ai/CliBackend.h"
#include "ai/LoginDialog.h"
#include "build/Toolchains.h"
#include "theme/Theme.h"
#include "ui/Label.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/clipbrd.h>
#include <wx/combobox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/tglbtn.h>
#include <wx/tokenzr.h>
#include <algorithm>
#include <string>
#include <vector>

namespace {

const char* kSystemPrompt =
    "You are a coding assistant inside turboIDE, a lightweight code editor. Be concise and practical. "
    "Put code in fenced code blocks with a language tag. Reply in the user's language.";

wxString Key(AiProvider p, const char* leaf) { return wxString("ai/") + ProviderKey(p) + "/" + leaf; }

std::vector<wxString> CliModels(AiProvider p) {
    switch (p) {
        case AiProvider::Claude: return {"default", "sonnet", "opus", "haiku"};
        case AiProvider::Gemini: return {"default", "gemini-2.5-pro", "gemini-2.5-flash"};
        case AiProvider::OpenAI: return {"default"};
    }
    return {"default"};
}

wxString Preferred(AiProvider p, const std::vector<wxString>& models) {
    const char* want = p == AiProvider::Claude ? "sonnet" : p == AiProvider::Gemini ? "flash" : "";
    if (*want)
        for (const wxString& m : models)
            if (m.Contains(want)) return m;
    return models.empty() ? wxString() : models.front();
}

}  // namespace

AiPanel::AiPanel(wxWindow* parent, AiHost* host) : wxPanel(parent, wxID_ANY), m_host(host) {
    const int gap = FromDIP(6);
    const wxString providers[] = {"Claude", "Gemini", "OpenAI"};
    m_provider = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, 3, providers);
    m_provider->SetSelection(static_cast<int>(config::Int("ai/provider", 0)) % 3);
    m_model = new wxComboBox(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_DROPDOWN);
    m_model->SetToolTip("Model (bisa diketik manual)");
    m_login = new wxButton(this, wxID_ANY, "Login…", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_status = new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END);
    m_status->SetFont(theme::UiFont(-1));
    m_chat = new ChatView(this);
    m_attFile = new wxToggleButton(this, wxID_ANY, "+ File", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_attFile->SetToolTip("Lampirkan isi file aktif ke pesan");
    m_attSel = new wxToggleButton(this, wxID_ANY, "+ Seleksi", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_attSel->SetToolTip("Lampirkan teks yang diseleksi di editor");
    m_allowEdits = new wxCheckBox(this, wxID_ANY, "Agent boleh edit file");
    m_allowEdits->SetValue(config::Bool("ai/allow_edits", false));
    m_allowEdits->SetToolTip("Mode CLI: izinkan agent mengubah file di folder proyek");
    m_input = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(-1, FromDIP(64)),
                             wxTE_MULTILINE | wxBORDER_NONE);
    m_input->SetHint("Tanya AI… (Enter kirim, Shift+Enter baris baru)");
    m_send = new wxButton(this, wxID_ANY, "Kirim");
    m_stop = new wxButton(this, wxID_ANY, "Stop");
    m_new = new wxButton(this, wxID_ANY, "Chat baru");
    m_stop->Enable(false);

    auto* head = new wxBoxSizer(wxHORIZONTAL);
    head->Add(m_provider, 0, wxRIGHT, gap);
    head->Add(m_model, 1, wxRIGHT, gap);
    head->Add(m_login, 0);
    auto* att = new wxBoxSizer(wxHORIZONTAL);
    att->Add(m_attFile, 0, wxRIGHT, gap);
    att->Add(m_attSel, 0, wxRIGHT, gap);
    att->AddStretchSpacer();
    att->Add(m_allowEdits, 0, wxALIGN_CENTER_VERTICAL);
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->Add(m_new, 0);
    buttons->AddStretchSpacer();
    buttons->Add(m_stop, 0, wxRIGHT, gap);
    buttons->Add(m_send, 0);
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(head, 0, wxEXPAND | wxALL, gap);
    col->Add(m_status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, gap);
    col->Add(m_chat, 1, wxEXPAND);
    col->Add(att, 0, wxEXPAND | wxALL, gap);
    col->Add(m_input, 0, wxEXPAND | wxLEFT | wxRIGHT, gap);
    col->Add(buttons, 0, wxEXPAND | wxALL, gap);
    SetSizer(col);

    m_provider->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnProviderChanged(); });
    auto saveModel = [this](wxCommandEvent&) {
        if (!m_refreshing) config::Set(Key(Provider(), "model"), m_model->GetValue());
    };
    m_model->Bind(wxEVT_COMBOBOX, saveModel);
    m_model->Bind(wxEVT_TEXT, saveModel);
    m_login->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (ShowLoginDialog(this, Provider())) {
            RefreshModels();
            RefreshStatus();
        }
    });
    m_allowEdits->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { config::SetBool("ai/allow_edits", m_allowEdits->GetValue()); });
    m_send->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Send(); });
    m_stop->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { if (m_active) m_active->Cancel(); });
    m_new->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (m_busy) return;
        m_history.clear();
        m_chat->ClearChat();
        m_host->AiCli()->ResetSession();
    });
    m_input->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
        if ((e.GetKeyCode() == WXK_RETURN || e.GetKeyCode() == WXK_NUMPAD_ENTER) && !e.ShiftDown()) {
            Send();
            return;
        }
        e.Skip();
    });
    m_chat->onCodeAction = [this](const wxString& code, ChatView::CodeAction a) {
        if (a == ChatView::CopyCode) {
            if (wxTheClipboard->Open()) {
                wxTheClipboard->SetData(new wxTextDataObject(code));
                wxTheClipboard->Close();
            }
            return;
        }
        m_host->AiInsertCode(code, a == ChatView::ReplaceSelection);
    };
    RefreshModels();
    RefreshStatus();
    UpdateAttachLabels();
    ApplyTheme();
}

AiPanel::~AiPanel() {
    m_host->AiApi()->Detach();  // panel ditutup: hentikan & lepas callback
    m_host->AiCli()->Detach();
}

AiProvider AiPanel::Provider() const { return static_cast<AiProvider>(std::max(0, m_provider->GetSelection())); }

void AiPanel::ApplyTheme() {
    const Theme& t = theme::Current();
    theme::ApplyWindowColours(this, t.panel, t.text);
    m_status->SetForegroundColour(t.subtext);
    theme::ApplyWindowColours(m_input, t.bg, t.text);
    m_allowEdits->SetForegroundColour(t.text);
    m_chat->ApplyTheme();
    Refresh();
}

void AiPanel::FocusInput() { m_input->SetFocus(); }

void AiPanel::UpdateAttachLabels() {
    wxString name = m_host->AiActiveFileName();
    m_attFile->SetLabel(name.empty() ? wxString("+ File") : "+ " + NoMnemonic(name));
    m_attFile->Enable(!name.empty());
    Layout();
}

void AiPanel::OnProviderChanged() {
    if (m_busy) {
        m_provider->SetSelection(static_cast<int>(config::Int("ai/provider", 0)) % 3);
        return;
    }
    config::SetInt("ai/provider", m_provider->GetSelection());
    RefreshModels();
    RefreshStatus();
}

void AiPanel::RefreshModels() {
    const AiProvider p = Provider();
    const AiMode mode = ModeOf(p);
    std::vector<wxString> models;
    if (mode == AiMode::Cli) models = CliModels(p);
    else if (mode == AiMode::ApiKey) {
        wxStringTokenizer tk(config::Str(Key(p, "models")), ",");
        while (tk.HasMoreTokens()) models.push_back(tk.GetNextToken());
    }
    // Clear() memicu wxEVT_TEXT kosong: baca pilihan tersimpan dulu & tahan handler simpan.
    const wxString saved = config::Str(Key(p, "model"));
    m_refreshing = true;
    m_model->Clear();
    for (const wxString& m : models) m_model->Append(m);
    bool known = false;
    for (const wxString& m : models) known = known || m == saved;
    // Mode CLI: "default" = pakai model yang diatur di CLI itu sendiri.
    wxString fallback = mode == AiMode::Cli ? wxString("default") : Preferred(p, models);
    m_model->ChangeValue(known || (mode == AiMode::ApiKey && !saved.empty()) ? saved : fallback);
    m_refreshing = false;
    m_allowEdits->Enable(mode == AiMode::Cli);
}

void AiPanel::RefreshStatus() {
    if (m_busy) return;
    const AiProvider p = Provider();
    switch (ModeOf(p)) {
        case AiMode::ApiKey:
            m_status->SetLabelText(ApiBackend::ApiKey(p).empty() ? "○ API key hilang dari keychain — klik Login"
                                                             : "● API key (keychain) · streaming langsung");
            break;
        case AiMode::Cli: {
            wxString exe = toolchains::Find(ProviderCli(p));
            m_status->SetLabelText(exe.empty() ? wxString("⚠ ") + ProviderCli(p) + " tidak ditemukan — klik Login"
                                           : "● Akun via CLI resmi · " + exe);
            break;
        }
        case AiMode::None:
            m_status->SetLabelText("○ Belum login — klik Login…");
            break;
    }
    m_status->SetToolTip(m_status->GetLabelText());
}

void AiPanel::SetBusy(bool busy) {
    m_busy = busy;
    m_send->Enable(!busy);
    m_stop->Enable(busy);
    m_new->Enable(!busy);
    m_provider->Enable(!busy);
    if (busy) m_status->SetLabelText("● Menjawab…");
    else RefreshStatus();
}

void AiPanel::Send() {
    if (m_busy) return;
    wxString q = m_input->GetValue();
    q.Trim().Trim(false);
    if (q.empty()) return;
    const AiProvider p = Provider();
    const AiMode mode = ModeOf(p);
    if (mode == AiMode::None) {
        if (ShowLoginDialog(this, p)) { RefreshModels(); RefreshStatus(); }
        return;
    }
    AiBackend* backend = mode == AiMode::ApiKey ? static_cast<AiBackend*>(m_host->AiApi()) : m_host->AiCli();
    std::string msg;
    wxString shown = q;
    if (m_attFile->GetValue() && m_attFile->IsEnabled()) {
        wxString lang;
        const wxString name = m_host->AiActiveFileName();
        if (mode == AiMode::Cli) {
            msg += "File aktif di editor: " + name.utf8_string() + "\n\n";
        } else {
            std::string text = m_host->AiActiveFileText(100 * 1024, &lang);
            msg += "File `" + name.utf8_string() + "`:\n```" + lang.Lower().utf8_string() + "\n" + text + "\n```\n\n";
        }
        shown += "   [+ " + name + "]";
    }
    if (m_attSel->GetValue()) {
        std::string sel = m_host->AiSelection();
        if (!sel.empty()) {
            msg += "Seleksi di editor:\n```\n" + sel + "\n```\n\n";
            shown += "   [+ seleksi]";
        }
    }
    msg += q.utf8_string();
    m_history.push_back({true, msg});
    if (m_history.size() > 20) m_history.erase(m_history.begin(), m_history.end() - 20);

    AiRequest r;
    r.provider = p;
    r.model = m_model->GetValue();
    r.history = m_history;
    r.system = kSystemPrompt;
    r.cwd = m_host->AiWorkDir();
    r.allowEdits = m_allowEdits->GetValue();

    m_chat->AddUser(shown);
    m_chat->BeginAssistant(mode == AiMode::Cli ? wxString(ProviderCli(p)) + " (agent)" : wxString(ProviderName(p)));
    m_reply.clear();
    AiCallbacks cb;
    cb.onText = [this](const std::string& s) {
        m_reply += s;
        m_chat->AppendAssistant(s);
    };
    cb.onInfo = [this](const std::string& s) { m_chat->AddInfo(s); };
    cb.onError = [this](const std::string& s) { m_chat->AddError(s); };
    cb.onDone = [this, mode] {
        m_chat->EndAssistant();
        if (!m_reply.empty()) m_history.push_back({false, m_reply});
        else if (!m_history.empty() && m_history.back().user) m_history.pop_back();
        m_active = nullptr;
        SetBusy(false);
        if (mode == AiMode::Cli) m_host->AiAgentFinished();
        if (onTurnDone) onTurnDone();
    };
    wxString err;
    if (!backend->Start(r, cb, &err)) {
        m_chat->AddError(err.utf8_string());
        m_chat->EndAssistant();
        m_history.pop_back();
        return;
    }
    m_active = backend;
    m_input->Clear();
    SetBusy(true);
}

void AiPanel::SendForTest(const wxString& text) {
    m_input->ChangeValue(text);
    Send();
    if (!m_busy && onTurnDone) onTurnDone();  // gagal mulai: tetap laporkan
}

wxString AiPanel::ChatText() const { return m_chat->GetText(); }
