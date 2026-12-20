#pragma once
#include "ai/AiTypes.h"
#include "util/StdinFeeder.h"

#include <wx/event.h>
#include <wx/timer.h>

#include <yyjson/yyjson.h>
#include <string>

class wxProcess;

// Mode "Akun": menjalankan CLI resmi (claude / codex / gemini) secara headless.
// Login langganan dikerjakan CLI itu sendiri — turboIDE tidak menyentuh token.
// Prosesnya hidup hanya selama menjawab.
class CliBackend : public wxEvtHandler, public AiBackend {
public:
    CliBackend();
    ~CliBackend() override;

    bool Start(const AiRequest& r, AiCallbacks cb, wxString* err) override;
    void Cancel() override;
    void Detach() override;
    bool Busy() const override { return m_proc != nullptr; }
    void ResetSession() { m_claudeSession.clear(); }

    void OnProcessEnd(int status);

    static wxString LoginCommand(AiProvider p);  // perintah login resmi, dijalankan di terminal sistem

private:
    void OnTimer(wxTimerEvent&);
    void Pump();
    void HandleLine(const std::string& line);
    void Claude(yyjson_val* root);
    void Codex(yyjson_val* root);
    void Gemini(yyjson_val* root);
    void Text(const std::string& s);
    void Info(const std::string& s);
    void Error(const std::string& s);
    std::string ToolSummary(const std::string& name, yyjson_val* input);

    wxProcess* m_proc = nullptr;
    long m_pid = 0;
    wxTimer m_timer;
    AiCallbacks m_cb;
    AiProvider m_provider = AiProvider::Claude;
    wxString m_cwd;
    std::string m_out, m_err;
    bool m_json = true;
    bool m_streamed = false;   // pesan Claude ini sudah tampil lewat partial delta
    bool m_gotText = false;
    bool m_needBreak = false;  // pisahkan teks setelah aktivitas tool / pesan baru
    bool m_endsNewline = true;
    bool m_failed = false;
    wxString m_claudeSession;
    StdinFeeder m_feed;  // prompt dikirim bertahap (bisa > 64 KB dengan lampiran)
};
