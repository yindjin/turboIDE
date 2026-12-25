#pragma once
#include "ai/AiTypes.h"

#include <wx/panel.h>

#include <string>

class ApiBackend;
class ChatBox;
class TermView;
class wxButton;
class wxChoice;
class wxStaticText;

// Yang dibutuhkan AI box dari jendela utama.
class AiHost {
public:
    virtual ~AiHost() = default;
    virtual wxString AiActiveFileName() = 0;
    virtual std::string AiActiveFileText(size_t maxBytes, wxString* lang) = 0;
    virtual std::string AiSelection() = 0;
    virtual bool AiSelectedLines(int* first, int* last) = 0;  // mulai dari 1; false = tidak ada seleksi
    virtual bool AiSaveActiveFile(wxString* path) = 0;  // agent membaca dari disk; path "" = belum pernah disimpan
    virtual wxString AiWorkDir() = 0;
    virtual void AiInsertCode(const wxString& code, bool replaceSelection) = 0;
    virtual void AiOpenFile(const wxString& path, int line) = 0;
    virtual void AiNotify(const wxString& text) = 0;  // pesan singkat di status bar
    virtual ApiBackend* AiApi() = 0;
};

// AI Agent Box: CLI resmi (claude / gemini / codex) di terminal sungguhan, atau chat sederhana lewat API key.
// Dibuat saat pertama dibuka, dihancurkan saat ditutup.
class AiPanel : public wxPanel {
public:
    AiPanel(wxWindow* parent, AiHost* host, bool signIn);  // signIn: jalankan dulu login resmi CLI-nya

    void ApplyTheme();
    void FocusInput();
    void UpdateAttachLabels();
    void Login();
    bool HasSession() const;  // terminalnya hidup: tutup = sembunyikan, supaya pekerjaannya berlanjut
    bool ConfirmStop(const wxString& question);  // true = boleh dihentikan (tidak ada yang berjalan, atau user setuju)

    TermView* Terminal() const { return m_term; }
    ChatBox* Chat() const { return m_chat; }

private:
    AiProvider Provider() const;
    void Open(bool signIn);  // terminal atau chat, sesuai cara login penyedia yang dipilih
    void Attach(bool selection);
    void OpenLink(const wxString& url);
    void SetStatus(const wxString& s);

    AiHost* m_host;
    wxChoice* m_provider;
    wxButton* m_file;
    wxButton* m_selection;
    wxButton* m_login;
    wxStaticText* m_status;
    TermView* m_term = nullptr;
    ChatBox* m_chat = nullptr;
    int m_current = 0;    // penyedia yang sedang terbuka
    wxString m_workDir;   // folder sesi terminal
    wxString m_idle;      // status selama CLI tidak memberi judul
};
