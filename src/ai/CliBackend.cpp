#include "ai/CliBackend.h"

#include "build/Runner.h"
#include "build/Toolchains.h"
#include "util/Argv.h"
#include "util/Json.h"
#include "util/ShellEnv.h"

#include <wx/filename.h>
#include <wx/process.h>
#include <wx/stream.h>

#include <map>
#include <string>
#include <vector>

namespace {

class CliProcess : public wxProcess {
public:
    explicit CliProcess(CliBackend* owner) : wxProcess(nullptr), m_owner(owner) { Redirect(); }
    void OnTerminate(int pid, int status) override {
        if (m_owner) m_owner->OnProcessEnd(status);
        delete this;
    }
    CliBackend* m_owner;
};

// Hasil `<cli> --help`, di-cache per executable, untuk mendeteksi flag yang didukung.
const wxString& HelpText(const wxString& exe) {
    static std::map<wxString, wxString> cache;
    auto it = cache.find(exe);
    if (it != cache.end()) return it->second;
    wxArrayString out, err;
    wxExecute("\"" + exe + "\" --help", out, err, wxEXEC_SYNC | wxEXEC_NODISABLE);
    wxString all;
    for (const wxString& l : out) all += l + "\n";
    for (const wxString& l : err) all += l + "\n";
    return cache[exe] = all;
}

std::string Transcript(const std::vector<AiMessage>& h, size_t maxChars) {
    if (h.size() <= 1) return h.empty() ? std::string() : h.back().text;
    std::string past;
    for (size_t i = h.size() - 1; i-- > 0;) {
        std::string item = (h[i].user ? "User: " : "Assistant: ") + h[i].text + "\n\n";
        if (past.size() + item.size() > maxChars) break;
        past = item + past;
    }
    return "Percakapan sebelumnya:\n\n" + past + "Permintaan terbaru:\n" + h.back().text;
}

}  // namespace

wxString CliBackend::LoginCommand(AiProvider p) {
    wxString exe = toolchains::Find(ProviderCli(p));
    if (exe.empty()) exe = ProviderCli(p);
    const wxString q = "\"" + exe + "\"";
    switch (p) {
        case AiProvider::Claude:  // langsung ke login claude.ai di browser (tanpa mengetik /login)
            return HelpText(exe).Contains("auth") ? q + " auth login" : q;
        case AiProvider::OpenAI: return q + " login";  // Sign in with ChatGPT
        case AiProvider::Gemini: return q;             // pilih "Login with Google" saat diminta
    }
    return q;
}

CliBackend::CliBackend() {
    m_timer.SetOwner(this);
    Bind(wxEVT_TIMER, &CliBackend::OnTimer, this);
}

CliBackend::~CliBackend() {
    if (m_proc) {
        static_cast<CliProcess*>(m_proc)->m_owner = nullptr;
        wxProcess::Kill(m_pid, wxSIGKILL, wxKILL_CHILDREN);
    }
}

bool CliBackend::Start(const AiRequest& r, AiCallbacks cb, wxString* err) {
    if (m_proc) {
        *err = "Agent masih berjalan.";
        return false;
    }
    const wxString key = ProviderCli(r.provider);
    const wxString exe = toolchains::Find(key);
    if (exe.empty()) {
        *err = "'" + key + "' tidak ditemukan. Install: " + toolchains::InstallHint(key);
        return false;
    }
    const bool hasModel = !r.model.empty() && r.model != "default";
    wxArrayString argv;
    argv.Add(exe);
    std::string prompt;
    m_json = true;
    switch (r.provider) {
        case AiProvider::Claude:
            for (const char* a : {"-p", "--output-format", "stream-json", "--verbose", "--include-partial-messages"})
                argv.Add(a);
            if (r.allowEdits) { argv.Add("--permission-mode"); argv.Add("acceptEdits"); }
            if (hasModel) { argv.Add("--model"); argv.Add(r.model); }
            if (!m_claudeSession.empty()) { argv.Add("--resume"); argv.Add(m_claudeSession); }
            prompt = m_claudeSession.empty() ? Transcript(r.history, 8000) : r.history.back().text;
            break;
        case AiProvider::OpenAI:
            for (const char* a : {"exec", "--json", "--skip-git-repo-check", "--sandbox"}) argv.Add(a);
            argv.Add(r.allowEdits ? "workspace-write" : "read-only");
            if (hasModel) { argv.Add("--model"); argv.Add(r.model); }
            argv.Add("-");  // prompt dibaca dari stdin
            prompt = Transcript(r.history, 8000);
            break;
        case AiProvider::Gemini: {
            const wxString& help = HelpText(exe);
            if (help.Contains("--output-format")) { argv.Add("--output-format"); argv.Add("stream-json"); }
            else m_json = false;
            if (r.allowEdits) {
                if (help.Contains("--approval-mode")) { argv.Add("--approval-mode"); argv.Add("auto_edit"); }
                else argv.Add("--yolo");  // versi lama: satu-satunya mode tanpa prompt
            }
            if (hasModel) { argv.Add("-m"); argv.Add(r.model); }
            prompt = Transcript(r.history, 8000);
            break;
        }
    }
    wxExecuteEnv env;
    env.cwd = r.cwd;
    env.env = shellenv::ChildEnv({{"NO_COLOR", "1"}, {"FORCE_COLOR", "0"}});
    auto* proc = new CliProcess(this);
    long pid = ExecArgv(argv, wxEXEC_ASYNC | wxEXEC_MAKE_GROUP_LEADER | wxEXEC_HIDE_CONSOLE, proc, &env);
    if (pid <= 0) {
        proc->m_owner = nullptr;
        delete proc;
        *err = "Gagal menjalankan " + exe;
        return false;
    }
    m_proc = proc;
    m_pid = pid;
    m_cb = std::move(cb);
    m_provider = r.provider;
    m_cwd = r.cwd;
    m_out.clear();
    m_err.clear();
    m_streamed = m_gotText = m_needBreak = m_failed = false;
    m_endsNewline = true;
    prompt.push_back('\n');
    m_feed.Reset();
    m_feed.Queue(prompt);
    m_feed.CloseWhenDrained();
    m_feed.Pump(proc);
    m_timer.Start(40);
    return true;
}

void CliBackend::Cancel() {
    if (m_proc) wxProcess::Kill(m_pid, wxSIGTERM, wxKILL_CHILDREN);
}

void CliBackend::Detach() {
    m_cb = {};
    Cancel();
}

void CliBackend::OnTimer(wxTimerEvent&) {
    Pump();
    if (m_proc) m_feed.Pump(m_proc);
}

void CliBackend::Pump() {
    if (!m_proc) return;
    char buf[16384];
    if (wxInputStream* in = m_proc->GetInputStream()) {
        for (int g = 0; g < 64 && in->CanRead(); ++g) {
            in->Read(buf, sizeof buf);
            size_t n = in->LastRead();
            if (!n) break;
            if (!m_json) {  // CLI tanpa mode JSON: teks apa adanya
                Text(StripAnsi(std::string(buf, n)));
                continue;
            }
            m_out.append(buf, n);
            size_t nl;
            while ((nl = m_out.find('\n')) != std::string::npos) {
                std::string line = m_out.substr(0, nl);
                m_out.erase(0, nl + 1);
                HandleLine(line);
            }
        }
    }
    if (wxInputStream* er = m_proc->GetErrorStream()) {
        for (int g = 0; g < 16 && er->CanRead(); ++g) {
            er->Read(buf, sizeof buf);
            size_t n = er->LastRead();
            if (!n) break;
            m_err.append(buf, n);
            if (m_err.size() > 16384) m_err.erase(0, m_err.size() - 16384);
        }
    }
}

void CliBackend::OnProcessEnd(int status) {
    Pump();
    if (!m_out.empty()) {
        std::string rest;
        rest.swap(m_out);
        HandleLine(rest);
    }
    m_timer.Stop();
    m_proc = nullptr;
    m_pid = 0;
    if (m_feed.Pending() > 0 || m_feed.Failed())
        Error(wxString::Format("Prompt tidak terkirim seluruhnya ke CLI (%zu byte tersisa).", m_feed.Pending()).utf8_string());
    m_feed.Reset();
    if (status != 0 && !m_failed) {
        std::string tail = StripAnsi(m_err);
        if (tail.size() > 1500) tail = tail.substr(tail.size() - 1500);
        Error(tail.empty() ? "CLI berhenti dengan exit " + std::to_string(status) : tail);
    }
    if (m_failed && m_provider == AiProvider::Claude) m_claudeSession.clear();
    auto done = m_cb.onDone;
    m_cb = {};
    if (done) done();
}

void CliBackend::Text(const std::string& s) {
    if (s.empty()) return;
    if (m_needBreak && m_gotText && m_cb.onText) m_cb.onText(m_endsNewline ? "\n" : "\n\n");
    m_needBreak = false;
    m_gotText = true;
    if (m_cb.onText) m_cb.onText(s);
    m_endsNewline = s.back() == '\n';
}

void CliBackend::Info(const std::string& s) {
    m_needBreak = true;
    m_endsNewline = true;  // baris aktivitas selalu berdiri sendiri
    if (m_cb.onInfo && !s.empty()) m_cb.onInfo(s);
}

void CliBackend::Error(const std::string& s) {
    m_failed = true;
    if (m_cb.onError) m_cb.onError(s.empty() ? std::string("error") : s);
}

std::string CliBackend::ToolSummary(const std::string& name, yyjson_val* input) {
    std::string arg;
    for (const char* k : {"/file_path", "/path", "/notebook_path", "/command", "/pattern", "/url", "/query"}) {
        arg = json::Str(input, k);
        if (!arg.empty()) break;
    }
    std::string cwd = m_cwd.utf8_string();
    if (!cwd.empty() && arg.rfind(cwd + "/", 0) == 0) arg = arg.substr(cwd.size() + 1);
    if (arg.size() > 90) arg = arg.substr(0, 87) + "…";
    return "▸ " + name + (arg.empty() ? "" : " " + arg);
}

void CliBackend::HandleLine(const std::string& raw) {
    std::string line = raw;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) return;
    json::Doc d(line);
    yyjson_val* root = d.Root();
    if (!root || !yyjson_is_obj(root)) {  // baris non-JSON (peringatan, banner) tetap ditampilkan
        Text(StripAnsi(line) + "\n");
        return;
    }
    switch (m_provider) {
        case AiProvider::Claude: Claude(root); break;
        case AiProvider::OpenAI: Codex(root); break;
        case AiProvider::Gemini: Gemini(root); break;
    }
}

void CliBackend::Claude(yyjson_val* root) {
    const std::string type = json::Str(root, "/type");
    std::string sid = json::Str(root, "/session_id");
    if (!sid.empty()) m_claudeSession = wxString::FromUTF8(sid);
    if (type == "stream_event") {
        yyjson_val* ev = json::Get(root, "/event");
        const std::string et = json::Str(ev, "/type");
        if (et == "message_start") {
            m_streamed = false;
            m_needBreak = m_gotText;  // pesan assistant baru → paragraf baru
        }
        else if (et == "content_block_delta" && json::Str(ev, "/delta/type") == "text_delta") {
            Text(json::Str(ev, "/delta/text"));
            m_streamed = true;
        }
    } else if (type == "assistant") {
        yyjson_val* content = json::Get(root, "/message/content");
        size_t i, n;
        yyjson_val* block;
        if (content && yyjson_is_arr(content)) {
            yyjson_arr_foreach(content, i, n, block) {
                const std::string bt = json::Str(block, "/type");
                if (bt == "text" && !m_streamed) Text(json::Str(block, "/text"));
                else if (bt == "tool_use") Info(ToolSummary(json::Str(block, "/name"), json::Get(block, "/input")));
            }
        }
        m_streamed = false;
    } else if (type == "result") {
        const std::string sub = json::Str(root, "/subtype");
        if (json::Bool(root, "/is_error") || (!sub.empty() && sub != "success")) {
            std::string msg = json::Str(root, "/result");
            Error(msg.empty() ? sub : msg);
        } else if (!m_gotText) {
            Text(json::Str(root, "/result"));
        }
    }
}

void CliBackend::Codex(yyjson_val* root) {
    const std::string type = json::Str(root, "/type");
    if (!type.empty()) {
        yyjson_val* item = json::Get(root, "/item");
        const std::string it = json::Str(item, "/type");
        if (type == "item.started" && it == "command_execution") {
            yyjson_val* cmd = json::Get(item, "/command");
            std::string c = json::Str(cmd);
            if (cmd && yyjson_is_arr(cmd)) {
                size_t i, n;
                yyjson_val* v;
                yyjson_arr_foreach(cmd, i, n, v) c += (c.empty() ? "" : " ") + json::Str(v);
            }
            Info("▸ $ " + c.substr(0, 120));
        } else if (type == "item.completed") {
            if (it == "agent_message") Text(json::Str(item, "/text"));
            else if (it == "file_change") {
                yyjson_val* changes = json::Get(item, "/changes");
                size_t i, n;
                yyjson_val* ch;
                if (changes && yyjson_is_arr(changes))
                    yyjson_arr_foreach(changes, i, n, ch) Info("▸ " + json::Str(ch, "/kind") + " " + json::Str(ch, "/path"));
            } else if (it == "error") Error(json::Str(item, "/message"));
        } else if (type == "turn.failed") {
            Error(json::Str(root, "/error/message"));
        } else if (type == "error") {
            Error(json::Str(root, "/message"));
        }
        return;
    }
    // Format event lama: {"id": "...", "msg": {...}}
    yyjson_val* msg = json::Get(root, "/msg");
    const std::string mt = json::Str(msg, "/type");
    if (mt == "agent_message_delta") {
        Text(json::Str(msg, "/delta"));
        m_streamed = true;
    } else if (mt == "agent_message") {
        if (!m_streamed) Text(json::Str(msg, "/message"));
        m_streamed = false;
    } else if (mt == "exec_command_begin") {
        Info("▸ $ command");
    } else if (mt == "error" || mt == "stream_error") {
        Error(json::Str(msg, "/message"));
    }
}

void CliBackend::Gemini(yyjson_val* root) {
    const std::string type = json::Str(root, "/type");
    if (type == "message") {
        if (json::Str(root, "/role") == "assistant") Text(json::Str(root, "/content"));
    } else if (type == "tool_use") {
        Info(ToolSummary(json::Str(root, "/tool_name"), json::Get(root, "/parameters")));
    } else if (type == "tool_result") {
        if (json::Str(root, "/status") == "error") Info("⚠ " + json::Str(root, "/error/message"));
    } else if (type == "error") {
        Error(json::Str(root, "/message"));
    } else if (type == "result") {
        if (json::Str(root, "/status") == "error") Error(json::Str(root, "/error/message"));
    } else if (!json::Str(root, "/response").empty()) {  // --output-format json (satu objek)
        Text(json::Str(root, "/response"));
    }
}
