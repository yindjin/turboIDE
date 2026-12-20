#pragma once
#include "ai/AiTypes.h"
#include "ai/SseParser.h"

#include <wx/event.h>
#include <wx/webrequest.h>
#include <functional>
#include <string>
#include <vector>

// Mode API key: HTTPS + streaming SSE langsung dari proses turboIDE, memakai
// stack HTTP milik OS lewat wxWebRequest (WinHTTP / NSURLSession / libcurl).
class ApiBackend : public wxEvtHandler, public AiBackend {
public:
    ApiBackend();
    ~ApiBackend() override;

    bool Start(const AiRequest& r, AiCallbacks cb, wxString* err) override;
    void Cancel() override;
    void Detach() override;
    bool Busy() const override { return m_busy; }

    using ModelsDone = std::function<void(bool ok, const std::vector<wxString>& models, const wxString& err)>;
    // Validasi key sekaligus ambil daftar model dari API (tidak ada nama model yang di-hardcode).
    static void ListModels(AiProvider p, const wxString& key, ModelsDone done);

    static wxString ApiKey(AiProvider p);  // keychain, atau key sesi bila keychain tidak tersedia
    static bool StoreApiKey(AiProvider p, const wxString& key);
    static void ForgetApiKey(AiProvider p);

private:
    void OnState(wxWebRequestEvent& e);
    void OnData(wxWebRequestEvent& e);
    void OnSse(const std::string& event, const std::string& data);
    void Finish();

    wxWebRequest m_req;
    SseParser m_sse;
    std::string m_errBody;
    AiCallbacks m_cb;
    AiProvider m_provider = AiProvider::Claude;
    bool m_busy = false;
    bool m_failed = false;
};

wxString BaseUrl(AiProvider p);
wxString HttpErrorMessage(int status, const std::string& body, const wxString& fallback);
