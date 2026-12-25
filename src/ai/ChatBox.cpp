#include "ai/ChatBox.h"

#include "ai/AiPanel.h"
#include "ai/ApiBackend.h"
#include "ai/ChatView.h"
#include "theme/Theme.h"
#include "ui/Label.h"

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/combobox.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>
#include <wx/tglbtn.h>
#include <wx/tokenzr.h>

namespace {

const char* kSystemPrompt =
    "You are a coding assistant inside turboIDE, a lightweight code editor. Be concise and practical. "
    "Put code in fenced code blocks with a language tag. Reply in the user's language.";

wxString Key(AiProvider p, const char* leaf) { return wxString("ai/") + ProviderKey(p) + "/" + leaf; }

wxString Preferred(AiProvider p, const std::vector<wxString>& models) {
    const char* want = p == AiProvider::Claude ? "sonnet" : p == AiProvider::Gemini ? "flash" : "";
    if (*want)
        for (const wxString& m : models)
            if (m.Contains(want)) return m;
    return models.empty() ? wxString() : models.front();
}

}  // namespace

ChatBox::ChatBox(wxWindow* parent, AiHost* host, AiProvider p) : wxPanel(parent, wxID_ANY), m_host(host), m_provider(p) {
    const int gap = FromDIP(6);
    m_chat = new ChatView(this);
    m_attFile = new wxToggleButton(this, wxID_ANY, "+ File", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_attFile->SetToolTip("Lampirkan isi file aktif ke pesan");
    m_attSel = new wxToggleButton(this, wxID_ANY, "+ Seleksi", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_attSel->SetToolTip("Lampirkan teks yang diseleksi di editor");
    m_input = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(-1, FromDIP(64)),
                             wxTE_MULTILINE | wxBORDER_NONE);
    m_input->SetHint("Tanya AI… (Enter kirim, Shift+Enter baris baru)");
    m_new = new wxButton(this, wxID_ANY, "Chat baru");
    m_model = new wxComboBox(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(80), -1), 0, nullptr, wxCB_DROPDOWN);
    m_model->SetToolTip("Model (bisa diketik manual)");
    m_stop = new wxButton(this, wxID_ANY, "Stop");
    m_stop->Enable(false);
    m_send = new wxButton(this, wxID_ANY, "Kirim");

    auto* att = new wxBoxSizer(wxHORIZONTAL);
    att->Add(m_attFile, 0, wxRIGHT, gap);
    att->Add(m_attSel, 0);
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->Add(m_new, 0, wxRIGHT, gap);
    buttons->Add(m_model, 1, wxRIGHT, gap);
    buttons->Add(m_stop, 0, wxRIGHT, gap);
    buttons->Add(m_send, 0);
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(m_chat, 1, wxEXPAND);
    col->Add(att, 0, wxEXPAND | wxALL, gap);
    col->Add(m_input, 0, wxEXPAND | wxLEFT | wxRIGHT, gap);
    col->Add(buttons, 0, wxEXPAND | wxALL, gap);
    SetSizer(col);

    auto saveModel = [this](wxCommandEvent&) {
        if (!m_filling) config::Set(Key(m_provider, "model"), m_model->GetValue());
    };
    m_model->Bind(wxEVT_COMBOBOX, saveModel);
    m_model->Bind(wxEVT_TEXT, saveModel);
    m_send->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Send(); });
    m_stop->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_host->AiApi()->Cancel(); });
    m_new->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (m_busy) return;
        m_history.clear();
        m_chat->ClearChat();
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
    FillModels();
    UpdateAttachLabels();
    ApplyTheme();
}

ChatBox::~ChatBox() { m_host->AiApi()->Detach(); }  // hentikan & lepas callback

void ChatBox::ApplyTheme() {
    const Theme& t = theme::Current();
    theme::ApplyWindowColours(this, t.panel, t.text);
    theme::ApplyWindowColours(m_input, t.bg, t.text);
    m_chat->ApplyTheme();
    Refresh();
}

void ChatBox::FocusInput() { m_input->SetFocus(); }

void ChatBox::UpdateAttachLabels() {
    const wxString name = m_host->AiActiveFileName();
    m_attFile->SetLabel(name.empty() ? wxString("+ File") : "+ " + NoMnemonic(name));
    m_attFile->Enable(!name.empty());
    Layout();
}

wxString ChatBox::Status() const {
    if (m_busy) return "● Menjawab…";
    if (ModeOf(m_provider) != AiMode::ApiKey) return "○ Belum login — klik Login…";
    return ApiBackend::ApiKey(m_provider).empty() ? "○ API key hilang dari keychain — klik Login"
                                                  : "● API key (keychain) · streaming langsung";
}

void ChatBox::FillModels() {
    std::vector<wxString> models;
    wxStringTokenizer tk(config::Str(Key(m_provider, "models")), ",");
    while (tk.HasMoreTokens()) models.push_back(tk.GetNextToken());
    wxString saved = config::Str(Key(m_provider, "model"));
    // Sampai versi 1.1.1 nama pendek untuk CLI ("default", "sonnet") tersimpan di tempat yang sama.
    if (saved == "default" || (m_provider == AiProvider::Claude && !saved.Contains("-"))) saved.clear();
    m_filling = true;
    for (const wxString& m : models) m_model->Append(m);
    m_model->ChangeValue(saved.empty() ? Preferred(m_provider, models) : saved);
    m_filling = false;
}

void ChatBox::SetBusy(bool busy) {
    m_busy = busy;
    m_send->Enable(!busy);
    m_stop->Enable(busy);
    m_new->Enable(!busy);
    if (onStatus) onStatus();
}

void ChatBox::Send() {
    if (m_busy) return;
    wxString q = m_input->GetValue();
    q.Trim().Trim(false);
    if (q.empty()) return;
    if (ModeOf(m_provider) != AiMode::ApiKey) {
        if (onLogin) onLogin();
        return;
    }
    std::string msg;
    wxString shown = q;
    if (m_attFile->GetValue() && m_attFile->IsEnabled()) {
        wxString lang;
        const wxString name = m_host->AiActiveFileName();
        const std::string text = m_host->AiActiveFileText(100 * 1024, &lang);
        msg += "File `" + name.utf8_string() + "`:\n```" + lang.Lower().utf8_string() + "\n" + text + "\n```\n\n";
        shown += "   [+ " + name + "]";
    }
    if (m_attSel->GetValue()) {
        const std::string sel = m_host->AiSelection();
        if (!sel.empty()) {
            msg += "Seleksi di editor:\n```\n" + sel + "\n```\n\n";
            shown += "   [+ seleksi]";
        }
    }
    msg += q.utf8_string();
    m_history.push_back({true, msg});
    if (m_history.size() > 20) m_history.erase(m_history.begin(), m_history.end() - 20);

    AiRequest r;
    r.provider = m_provider;
    r.model = m_model->GetValue();
    r.history = m_history;
    r.system = kSystemPrompt;

    m_chat->AddUser(shown);
    m_chat->BeginAssistant(ProviderName(m_provider));
    m_reply.clear();
    AiCallbacks cb;
    cb.onText = [this](const std::string& s) {
        m_reply += s;
        m_chat->AppendAssistant(s);
    };
    cb.onInfo = [this](const std::string& s) { m_chat->AddInfo(s); };
    cb.onError = [this](const std::string& s) { m_chat->AddError(s); };
    cb.onDone = [this] {
        m_chat->EndAssistant();
        if (!m_reply.empty()) m_history.push_back({false, m_reply});
        else if (!m_history.empty() && m_history.back().user) m_history.pop_back();
        SetBusy(false);
        if (onTurnDone) onTurnDone();
    };
    wxString err;
    if (!m_host->AiApi()->Start(r, cb, &err)) {
        m_chat->AddError(err.utf8_string());
        m_chat->EndAssistant();
        m_history.pop_back();
        return;
    }
    m_input->Clear();
    SetBusy(true);
}

void ChatBox::SendForTest(const wxString& text) {
    m_input->ChangeValue(text);
    Send();
    if (!m_busy && onTurnDone) onTurnDone();  // gagal mulai: tetap laporkan
}

wxString ChatBox::ChatText() const { return m_chat->GetText(); }
