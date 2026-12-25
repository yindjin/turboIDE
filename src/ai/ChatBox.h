#pragma once
#include "ai/AiTypes.h"

#include <wx/panel.h>

#include <functional>
#include <string>
#include <vector>

class AiHost;
class ChatView;
class wxButton;
class wxComboBox;
class wxTextCtrl;
class wxToggleButton;

// Chat sederhana untuk mode API key (streaming langsung dari API penyedia).
class ChatBox : public wxPanel {
public:
    ChatBox(wxWindow* parent, AiHost* host, AiProvider p);
    ~ChatBox() override;

    void ApplyTheme();
    void FocusInput();
    void UpdateAttachLabels();
    bool Busy() const { return m_busy; }
    wxString Status() const;

    // Uji otomatis: kirim teks seperti user lalu panggil onTurnDone saat selesai.
    void SendForTest(const wxString& text);
    wxString ChatText() const;
    std::function<void()> onTurnDone;

    std::function<void()> onStatus;  // Status() berubah
    std::function<void()> onLogin;   // belum login: tampilkan dialognya

private:
    void FillModels();
    void Send();
    void SetBusy(bool busy);

    AiHost* m_host;
    AiProvider m_provider;
    ChatView* m_chat;
    wxToggleButton* m_attFile;
    wxToggleButton* m_attSel;
    wxTextCtrl* m_input;
    wxComboBox* m_model;
    wxButton* m_send;
    wxButton* m_stop;
    wxButton* m_new;
    std::vector<AiMessage> m_history;
    std::string m_reply;
    bool m_busy = false;
    bool m_filling = false;
};
