#pragma once
#include "ai/AiTypes.h"

#include <wx/panel.h>
#include <functional>
#include <string>
#include <vector>

class ApiBackend;
class CliBackend;
class ChatView;
class wxButton;
class wxCheckBox;
class wxChoice;
class wxComboBox;
class wxStaticText;
class wxTextCtrl;
class wxToggleButton;

// Yang dibutuhkan AI box dari jendela utama.
class AiHost {
public:
    virtual ~AiHost() = default;
    virtual wxString AiActiveFileName() = 0;
    virtual std::string AiActiveFileText(size_t maxBytes, wxString* lang) = 0;
    virtual std::string AiSelection() = 0;
    virtual wxString AiWorkDir() = 0;
    virtual void AiInsertCode(const wxString& code, bool replaceSelection) = 0;
    virtual void AiAgentFinished() = 0;  // cek ulang file yang mungkin diedit agent
    virtual ApiBackend* AiApi() = 0;
    virtual CliBackend* AiCli() = 0;
};

// AI Agent Box. Dibuat saat pertama dibuka, dihancurkan saat ditutup.
class AiPanel : public wxPanel {
public:
    AiPanel(wxWindow* parent, AiHost* host);
    ~AiPanel() override;

    void ApplyTheme();
    void FocusInput();
    void UpdateAttachLabels();

    // Uji otomatis: kirim teks seperti user lalu panggil onTurnDone saat selesai.
    void SendForTest(const wxString& text);
    wxString ChatText() const;
    std::function<void()> onTurnDone;

private:
    AiProvider Provider() const;
    void OnProviderChanged();
    void RefreshModels();
    void RefreshStatus();
    void Send();
    void SetBusy(bool busy);

    AiHost* m_host;
    wxChoice* m_provider;
    wxComboBox* m_model;
    wxButton* m_login;
    wxStaticText* m_status;
    ChatView* m_chat;
    wxToggleButton* m_attFile;
    wxToggleButton* m_attSel;
    wxCheckBox* m_allowEdits;
    wxTextCtrl* m_input;
    wxButton* m_send;
    wxButton* m_stop;
    wxButton* m_new;
    std::vector<AiMessage> m_history;
    std::string m_reply;
    AiBackend* m_active = nullptr;
    bool m_busy = false;
    bool m_refreshing = false;
};
