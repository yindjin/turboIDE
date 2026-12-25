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
        if (s[i] == '\x1b' && i + 1 < s.size() && s[i + 1] == ']') {  // OSC, sampai BEL atau "ESC \\"
            size_t j = s.find_first_of("\x07\x1b", i + 2);
            if (j != std::string::npos && s[j] == '\x1b') ++j;
            i = j == std::string::npos ? s.size() : j;
            continue;
        }
        if (s[i] == '\x1b' && i + 1 < s.size()) {  // lainnya, mis. ESC ( B dari `tput sgr0`
            for (++i; i < s.size() && s[i] >= ' ' && s[i] <= '/';) ++i;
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
    Out(("$ " + DisplayCommand(s)).utf8_string() + "\n", kOutCmd);
    FlushOut();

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
        Out(("✘ Gagal menjalankan " + s.argv[0]).utf8_string() + "\n", kOutFail);
        FlushOut();
        Finish(false);
        return;
    }
    m_proc = p;
    m_pid = pid;
    m_pend[0].clear();
    m_pend[1].clear();
    m_partialOpen[0] = m_partialOpen[1] = false;
    m_feed.Reset();
    if (!s.stdinData.empty()) {  // SQL: kirim seluruh file/seleksi lalu tutup stdin
        m_feed.Queue(s.stdinData);
        m_feed.CloseWhenDrained();
    }
    m_feed.Pump(m_proc);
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
        Out(line + "\n", stream == 1 ? kOutStderr : kOutText, false);
        return;
    }
    ErrorLoc loc;
    static const ErrorContext kNone;
    const ErrorContext& ctx = m_idx < m_steps.size() ? m_steps[m_idx].errCtx : kNone;
    if (ParseErrorLine(line, ctx, &loc)) {
        Out(line + "\n", loc.warning ? kOutLinkWarn : kOutLinkErr, true, &loc);
        return;
    }
    Out(line + "\n", stream == 1 ? kOutStderr : kOutText);
}

void Runner::EmitPartial(int stream) {
    std::string& p = m_pend[stream];
    if (p.empty()) return;
    Out(StripAnsi(p), stream == 1 ? kOutStderr : kOutText, false);
    p.clear();
    m_partialOpen[stream] = true;
}

void Runner::Out(const std::string& text, int style, bool startsLine, const ErrorLoc* loc) {
    OutChunk c;
    c.text = text;
    c.style = style;
    c.startsLine = startsLine;
    if (loc) {
        c.hasLoc = true;
        c.loc = *loc;
    }
    m_batch.push_back(std::move(c));
}

void Runner::FlushOut() {
    if (m_batch.empty()) return;
    m_out->AppendChunks(m_batch);
    m_batch.clear();
}

void Runner::OnTimer(wxTimerEvent&) {
    if (!m_proc) return;
    Pump();
    if (!m_proc) return;
    m_feed.Pump(m_proc);
    long long now = wxGetLocalTimeMillis().GetValue();
    for (int s = 0; s < 2; ++s)
        if (!m_pend[s].empty() && now - m_lastData[s] > 120) EmitPartial(s);  // prompt tanpa newline
    FlushOut();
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
    // Input (mis. file SQL) yang tidak terkirim penuh = gagal, jangan dilaporkan sukses.
    const size_t unsent = m_feed.Pending();
    const bool inputLost = !s.stdinData.empty() && (unsent > 0 || m_feed.Failed());
    m_feed.Reset();
    if (m_stopping) {
        Out("■ Dihentikan\n", kOutFail);
        FlushOut();
        Finish(false);
        return;
    }
    if (inputLost)
        Out(wxString::Format("⚠ Input tidak terkirim seluruhnya: %zu dari %zu byte belum terkirim saat %s keluar.\n",
                             unsent, s.stdinData.size(), wxFileName(s.argv[0]).GetName()).utf8_string(),
            kOutFail);
    if (status != 0 || inputLost) {
        const wxString why = status != 0 ? wxString::Format("exit %d", status) : wxString("input terpotong");
        Out(wxString::Format("✘ %s gagal (%s) · %.2f s\n", s.title, why, secs).utf8_string(), kOutFail);
        if (!s.failHint.empty()) Out(("  " + s.failHint + "\n").utf8_string(), kOutInfo);
        FlushOut();
        Finish(false);
        return;
    }
    Out(wxString::Format("✔ %s selesai · %.2f s\n", s.title, secs).utf8_string(), kOutOk);
    FlushOut();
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
    m_feed.Queue(data);
    m_feed.Pump(m_proc);
    const bool continues = m_partialOpen[0] || m_partialOpen[1];  // menyambung prompt "Nama: "
    m_partialOpen[0] = m_partialOpen[1] = false;
    Out(data, kOutInput, !continues);
    FlushOut();
}

void Runner::SendEof() {
    if (!m_proc) return;
    m_feed.CloseWhenDrained();
    m_feed.Pump(m_proc);
}
