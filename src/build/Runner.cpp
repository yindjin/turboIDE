#include "build/Runner.h"

#include "util/Argv.h"
#include "util/ShellEnv.h"

#include <wx/filename.h>
#include <wx/process.h>
#include <wx/stream.h>
#include <wx/time.h>
#include <wx/utils.h>

#include <algorithm>

namespace {

class RunnerProcess : public wxProcess {
public:
    explicit RunnerProcess(Runner* owner) : wxProcess(nullptr), m_owner(owner) { Redirect(); }
    void OnTerminate(int pid, int status) override {
        if (m_owner) m_owner->OnProcessEnd(status);
        delete this;
    }
    Runner* m_owner;
};

constexpr size_t kMaxPending = 8192;

}  // namespace

std::string StripAnsi(const std::string& s) {
    if (s.find('\x1b') == std::string::npos) return s;
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\x1b' && i + 1 < s.size() && s[i + 1] == '[') {
            size_t j = i + 2;
            while (j < s.size() && !(s[j] >= '@' && s[j] <= '~')) ++j;
            i = j;
            continue;
        }
        if (s[i] == '\x1b' && i + 1 < s.size() && s[i + 1] == ']') {  // OSC … BEL
            size_t j = s.find('\x07', i);
            i = j == std::string::npos ? s.size() : j;
            continue;
        }
        out.push_back(s[i]);
    }
    return out;
}

wxString DisplayCommand(const BuildStep& s) {
    wxString out;
    for (size_t i = 0; i < s.argv.size(); ++i) {
        wxString a = s.argv[i];
        if (i == 0) a = wxFileName(a).GetFullName();
        else if (!s.cwd.empty() && a.StartsWith(s.cwd + wxFileName::GetPathSeparator()))
            a = a.Mid(s.cwd.length() + 1);
        if (a.StartsWith("--defaults-extra-file=")) a = "--defaults-extra-file=…";
        static const wxString home = wxGetHomeDir();
        if (!home.empty() && a.StartsWith(home + wxFileName::GetPathSeparator())) a = "~" + a.Mid(home.length());
        if (a.empty() || a.find_first_of(" \t\"'") != wxString::npos) a = "\"" + a + "\"";
        if (!out.empty()) out += " ";
        out += a;
    }
    return out;
}

Runner::Runner(OutputSink* out) : m_out(out) {
    m_timer.SetOwner(this);
    m_killTimer.SetOwner(this);
    m_urlTimer.SetOwner(this);
    Bind(wxEVT_TIMER, [this](wxTimerEvent& e) {
        if (&e.GetTimer() == &m_timer) OnTimer(e);
        else if (&e.GetTimer() == &m_killTimer) {
            if (m_proc) wxProcess::Kill(m_pid, wxSIGKILL, wxKILL_CHILDREN);
        } else if (&e.GetTimer() == &m_urlTimer) {
            if (m_proc && m_idx < m_steps.size()) wxLaunchDefaultBrowser(m_steps[m_idx].openUrlAfterStart);
        }
    });
}

Runner::~Runner() {
    if (m_proc) {
        static_cast<RunnerProcess*>(m_proc)->m_owner = nullptr;
        wxProcess::Kill(m_pid, wxSIGKILL, wxKILL_CHILDREN);
    }
}

void Runner::Run(std::vector<BuildStep> steps, std::function<void(bool ok)> done) {
    if (m_proc) return;
    m_steps = std::move(steps);
    m_idx = 0;
    m_done = std::move(done);
    m_stopping = false;
    StartStep();
}

void Runner::StartStep() {
    if (m_idx >= m_steps.size()) {
        Finish(true);
        return;
    }
    BuildStep& s = m_steps[m_idx];
    m_out->AppendLine(("$ " + DisplayCommand(s)).utf8_string(), kOutCmd);

    std::map<wxString, wxString> env = {
        {"PYTHONUNBUFFERED", "1"}, {"PYTHONIOENCODING", "utf-8"}, {"NO_COLOR", "1"}, {"FORCE_COLOR", "0"},
        {"CLICOLOR", "0"},         {"CARGO_TERM_COLOR", "never"}, {"TERM", "dumb"}};
    for (const auto& kv : s.env) env[kv.first] = kv.second;
    wxExecuteEnv xenv;
    xenv.cwd = s.cwd;
    xenv.env = shellenv::ChildEnv(env);

    auto* p = new RunnerProcess(this);
    long pid = ExecArgv(s.argv, wxEXEC_ASYNC | wxEXEC_MAKE_GROUP_LEADER | wxEXEC_HIDE_CONSOLE, p, &xenv);
    if (pid <= 0) {
        p->m_owner = nullptr;
        delete p;
        m_out->AppendLine(("✘ Gagal menjalankan " + s.argv[0]).utf8_string(), kOutFail);
        Finish(false);
        return;
    }
    m_proc = p;
    m_pid = pid;
    m_pend[0].clear();
    m_pend[1].clear();
    m_partialOpen[0] = m_partialOpen[1] = false;
    m_stdin = s.stdinData;
    m_stdinPos = 0;
    m_watch.Start();
    m_out->SetRunning(true);
    m_timer.Start(30);
    if (!s.openUrlAfterStart.empty()) m_urlTimer.StartOnce(800);
}

void Runner::Finish(bool ok) {
    m_timer.Stop();
    m_out->SetRunning(false);
    auto done = std::move(m_done);
    m_done = nullptr;
    if (done) done(ok);
}

void Runner::Pump() {
    if (!m_proc) return;
    char buf[16384];
    for (int s = 0; s < 2; ++s) {
        wxInputStream* in = s == 0 ? m_proc->GetInputStream() : m_proc->GetErrorStream();
        if (!in) continue;
        for (int guard = 0; guard < 64 && in->CanRead(); ++guard) {
            in->Read(buf, sizeof buf);
            size_t n = in->LastRead();
            if (n == 0) break;
            Feed(s, buf, n);
        }
    }
}

void Runner::Feed(int stream, const char* data, size_t n) {
    std::string& p = m_pend[stream];
    p.append(data, n);
    m_lastData[stream] = wxGetLocalTimeMillis().GetValue();
    size_t nl;
    while ((nl = p.find('\n')) != std::string::npos) {
        std::string line = p.substr(0, nl);
        p.erase(0, nl + 1);
        EmitLine(stream, std::move(line));
    }
    if (p.size() > kMaxPending) EmitPartial(stream);
}

void Runner::EmitLine(int stream, std::string line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    size_t cr = line.rfind('\r');  // progress bar: ambil teks setelah \r terakhir
    if (cr != std::string::npos) line = line.substr(cr + 1);
    line = StripAnsi(line);
    if (m_partialOpen[stream]) {  // awal baris sudah tampil sebagai prompt
        m_partialOpen[stream] = false;
        m_out->Append(line + "\n", stream == 1 ? kOutStderr : kOutText);
        return;
    }
    ErrorLoc loc;
    const ErrorContext& ctx = m_idx < m_steps.size() ? m_steps[m_idx].errCtx : ErrorContext();
    if (ParseErrorLine(line, ctx, &loc)) {
        m_out->AppendLine(line, loc.warning ? kOutLinkWarn : kOutLinkErr, &loc);
        return;
    }
    m_out->AppendLine(line, stream == 1 ? kOutStderr : kOutText);
}

void Runner::EmitPartial(int stream) {
    std::string& p = m_pend[stream];
    if (p.empty()) return;
    m_out->Append(StripAnsi(p), stream == 1 ? kOutStderr : kOutText);
    p.clear();
    m_partialOpen[stream] = true;
}

void Runner::OnTimer(wxTimerEvent&) {
    if (!m_proc) return;
    Pump();
    if (!m_proc) return;
    if (m_stdinPos < m_stdin.size()) {
        if (wxOutputStream* os = m_proc->GetOutputStream()) {
            size_t n = std::min<size_t>(16384, m_stdin.size() - m_stdinPos);
            os->Write(m_stdin.data() + m_stdinPos, n);
            m_stdinPos += os->LastWrite() ? os->LastWrite() : n;
        }
        if (m_stdinPos >= m_stdin.size()) m_proc->CloseOutput();
    }
    long long now = wxGetLocalTimeMillis().GetValue();
    for (int s = 0; s < 2; ++s)
        if (!m_pend[s].empty() && now - m_lastData[s] > 120) EmitPartial(s);  // prompt tanpa newline
}

void Runner::OnProcessEnd(int status) {
    Pump();  // stream masih valid di dalam OnTerminate
    for (int s = 0; s < 2; ++s)
        if (!m_pend[s].empty()) {
            std::string rest = m_pend[s];
            m_pend[s].clear();
            EmitLine(s, rest);
        }
    m_timer.Stop();
    m_killTimer.Stop();
    m_urlTimer.Stop();
    m_proc = nullptr;
    m_pid = 0;
    BuildStep& s = m_steps[m_idx];
    for (const wxString& f : s.tempFiles) wxRemoveFile(f);
    double secs = m_watch.Time() / 1000.0;
    if (m_stopping) {
        m_out->AppendLine("■ Dihentikan", kOutFail);
        Finish(false);
        return;
    }
    if (status != 0) {
        m_out->AppendLine(wxString::Format("✘ %s gagal (exit %d) · %.2f s", s.title, status, secs).utf8_string(),
                          kOutFail);
        if (!s.failHint.empty()) m_out->AppendLine(("  " + s.failHint).utf8_string(), kOutInfo);
        Finish(false);
        return;
    }
    m_out->AppendLine(wxString::Format("✔ %s selesai · %.2f s", s.title, secs).utf8_string(), kOutOk);
    ++m_idx;
    CallAfter([this] { StartStep(); });
}

void Runner::Stop() {
    if (!m_proc) return;
    m_stopping = true;
#ifdef __WXMSW__
    wxProcess::Kill(m_pid, wxSIGKILL, wxKILL_CHILDREN);
#else
    wxProcess::Kill(m_pid, wxSIGTERM, wxKILL_CHILDREN);
    m_killTimer.StartOnce(1500);
#endif
}

void Runner::SendInput(const wxString& text) {
    if (!m_proc) return;
    std::string data = text.utf8_string() + "\n";
    if (wxOutputStream* os = m_proc->GetOutputStream()) os->Write(data.data(), data.size());
    if (m_partialOpen[0] || m_partialOpen[1]) {
        m_partialOpen[0] = m_partialOpen[1] = false;
        m_out->Append(data, kOutInput);
    } else {
        m_out->AppendLine(text.utf8_string(), kOutInput);
    }
}

void Runner::SendEof() {
    if (m_proc) m_proc->CloseOutput();
}
