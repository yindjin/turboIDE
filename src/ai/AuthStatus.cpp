#include "ai/AuthStatus.h"

#include "build/Toolchains.h"
#include "util/Argv.h"
#include "util/Json.h"
#include "util/ShellEnv.h"

#include <wx/filename.h>
#include <wx/process.h>
#include <wx/stream.h>
#include <wx/timer.h>
#include <wx/utils.h>

namespace auth {
namespace {

// Perintah singkat async; stdout+stderr dikumpulkan saat proses selesai (keluaran
// status hanya beberapa ratus byte, jadi pipe tidak akan penuh).
class CaptureProcess : public wxProcess {
public:
    explicit CaptureProcess(std::function<void(int, const std::string&)> done)
        : wxProcess(nullptr), m_done(std::move(done)) {
        Redirect();
        m_timeout.SetOwner(this);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { wxProcess::Kill(GetPid(), wxSIGKILL, wxKILL_CHILDREN); });
    }
    void Started() { m_timeout.StartOnce(8000); }  // mis. CLI menunggu jaringan / input
    void OnTerminate(int, int status) override {
        m_timeout.Stop();
        std::string out;
        Drain(GetInputStream(), &out);
        Drain(GetErrorStream(), &out);
        auto done = std::move(m_done);
        delete this;
        if (done) done(status, out);
    }

private:
    static void Drain(wxInputStream* in, std::string* out) {
        char buf[4096];
        for (int guard = 0; in && guard < 64 && in->CanRead(); ++guard) {
            in->Read(buf, sizeof buf);
            if (in->LastRead() == 0) break;
            out->append(buf, in->LastRead());
        }
    }

    std::function<void(int, const std::string&)> m_done;
    wxTimer m_timeout;
};

}  // namespace

wxString LoginArguments(AiProvider p) {
    return p == AiProvider::Claude ? "auth login" : p == AiProvider::OpenAI ? "login" : "";
}

int ParseStatus(AiProvider p, int exitCode, const std::string& output, wxString* detail) {
    switch (p) {
        case AiProvider::Claude: {  // {"loggedIn": true, "authMethod": "claude.ai", …}
            const size_t b = output.find('{');
            if (b == std::string::npos) return Unknown;
            json::Doc d(output.substr(b));
            yyjson_val* r = d.Root();
            if (!r || !json::Get(r, "/loggedIn")) return Unknown;
            if (detail) *detail = wxString::FromUTF8(json::Str(r, "/authMethod"));
            return json::Bool(r, "/loggedIn") ? LoggedIn : LoggedOut;
        }
        case AiProvider::OpenAI: {  // "Logged in using ChatGPT" (exit 0) / "Not logged in" (exit 1)
            const wxString s = wxString::FromUTF8(output).Lower();
            if (s.Contains("not logged in")) return LoggedOut;
            if (exitCode != 0 || !s.Contains("logged in")) return Unknown;
            // Baris API key memuat key yang disamarkan — jangan ikut ditampilkan.
            if (detail) *detail = s.Contains("chatgpt") ? "ChatGPT" : s.Contains("api key") ? "API key" : "";
            return LoggedIn;
        }
        case AiProvider::Gemini: return Unknown;  // belum ada perintah status resmi
    }
    return Unknown;
}

void Probe(AiProvider p, std::function<void(int, const wxString&)> done) {
    const wxString exe = toolchains::Find(ProviderCli(p));
    if (exe.empty()) {
        done(Unknown, wxString());
        return;
    }
    if (p == AiProvider::Gemini) {
        // Gemini CLI belum punya perintah status: cukup lihat apakah file kredensial
        // "Login with Google" ada (isinya tidak dibaca). Tidak ada ≠ pasti belum login.
        wxFileName creds(wxGetHomeDir(), "oauth_creds.json");
        creds.AppendDir(".gemini");
        const bool has = creds.FileExists();
        done(has ? LoggedIn : Unknown, has ? wxString("Google") : wxString());
        return;
    }
    wxArrayString argv;
    argv.Add(exe);
    if (p == AiProvider::Claude) {
        argv.Add("auth");
        argv.Add("status");
        argv.Add("--json");
    } else {
        argv.Add("login");
        argv.Add("status");
    }
    auto* proc = new CaptureProcess([p, done](int rc, const std::string& out) {
        wxString detail;
        const int st = ParseStatus(p, rc, out, &detail);
        done(st, detail);
    });
    wxExecuteEnv env;
    env.cwd = wxGetHomeDir();
    env.env = shellenv::ChildEnv();  // CLI dari npm butuh PATH shell (node)
    if (ExecArgv(argv, wxEXEC_ASYNC | wxEXEC_HIDE_CONSOLE | wxEXEC_MAKE_GROUP_LEADER, proc, &env) <= 0) {
        delete proc;
        done(Unknown, wxString());
        return;
    }
    proc->Started();
}

const char* ApiKeyUrl(AiProvider p) {
    switch (p) {
        case AiProvider::Claude: return "https://console.anthropic.com/settings/keys";
        case AiProvider::OpenAI: return "https://platform.openai.com/api-keys";
        case AiProvider::Gemini: return "https://aistudio.google.com/apikey";
    }
    return "";
}

bool LooksLikeApiKey(AiProvider p, const wxString& text) {
    const wxString s = wxString(text).Trim().Trim(false);
    if (s.length() < 30 || s.length() > 300) return false;
    for (wxUniChar c : s)
        if (!(wxIsalnum(c) || c == '-' || c == '_')) return false;  // satu token, tanpa spasi
    switch (p) {
        case AiProvider::Claude: return s.StartsWith("sk-ant-");
        case AiProvider::OpenAI: return s.StartsWith("sk-") && !s.StartsWith("sk-ant-");
        case AiProvider::Gemini: return s.StartsWith("AIza");
    }
    return false;
}

}  // namespace auth
