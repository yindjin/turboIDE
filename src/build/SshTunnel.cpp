#include "build/SshTunnel.h"

#include "build/ProjectSettings.h"
#include "build/Toolchains.h"
#include "util/Argv.h"
#include "util/Askpass.h"
#include "util/ShellEnv.h"

#include <wx/process.h>
#include <wx/socket.h>
#include <wx/stream.h>
#include <wx/time.h>
#include <wx/utils.h>

#include <map>

namespace {

constexpr long long kIdleMs = 15 * 60 * 1000;     // tunnel tak terpakai selama ini → ditutup
constexpr long long kOpenTimeoutMs = 90 * 1000;   // termasuk waktu user mengetik passphrase

long long Now() { return wxGetLocalTimeMillis().GetValue(); }

class TunnelProcess : public wxProcess {
public:
    explicit TunnelProcess(SshTunnels* owner) : wxProcess(nullptr), m_owner(owner) { Redirect(); }
    void OnTerminate(int, int status) override {
        if (m_owner) m_owner->OnExit(this, status);
        delete this;
    }
    SshTunnels* m_owner;
};

// Port lokal yang sedang bebas (dipilih OS).
int FreeLocalPort() {
    wxIPV4address addr;
    addr.Hostname("127.0.0.1");
    addr.Service(0);
    wxSocketServer srv(addr);
    wxIPV4address got;
    if (!srv.IsOk() || !srv.GetLocal(got)) return 0;
    return got.Service();
}

// ssh baru membuka listener lokal setelah login berhasil: begitu port menerima koneksi,
// tunnel siap.
bool Listening(int port) {
    wxIPV4address addr;
    addr.Hostname("127.0.0.1");
    addr.Service(port);
    wxSocketClient c(wxSOCKET_BLOCK);
    c.SetTimeout(1);
    const bool ok = c.Connect(addr, true);
    c.Close();
    return ok;
}

wxString Bracket(const wxString& host) {  // IPv6 di argumen -L
    return host.Contains(":") && !host.StartsWith("[") ? "[" + host + "]" : host;
}

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

}  // namespace

struct SshTunnels::Tunnel {
    TunnelSpec spec;
    wxString key;
    TunnelProcess* proc = nullptr;
    long pid = 0;
    int port = 0;
    bool ready = false;
    bool cancelled = false;
    long long started = 0, lastUse = 0;
    std::string err;  // stderr ssh (dipotong)
    std::vector<Done> waiters;
};

namespace {
std::map<wxString, std::string>& LastErrors() {
    static std::map<wxString, std::string> m;
    return m;
}
}  // namespace

TunnelSpec TunnelSpec::From(const SqlConn& c) {
    TunnelSpec t;
    t.sshHost = wxString(c.sshHost).Trim().Trim(false);
    t.sshPort = c.sshPort.empty() ? wxString("22") : c.sshPort;
    t.sshUser = wxString(c.sshUser).Trim().Trim(false);
    t.sshKey = c.sshKey;
    t.dbHost = c.host.empty() ? wxString("127.0.0.1") : c.host;
    t.dbPort = c.port;
    return t;
}

wxString TunnelSpec::Key() const {
    return sshUser + "@" + sshHost + ":" + sshPort + "|" + sshKey + "|" + dbHost + ":" + dbPort;
}

wxString TunnelSpec::Label() const {
    return (sshUser.empty() ? wxString() : sshUser + "@") + sshHost + ":" + sshPort + " → " + dbHost + ":" + dbPort;
}

SshTunnels::SshTunnels() {
    m_tick.SetOwner(this);
    Bind(wxEVT_TIMER, &SshTunnels::OnTick, this);
}

SshTunnels::~SshTunnels() {
    for (auto& t : m_tunnels) {
        if (t->proc) t->proc->m_owner = nullptr;
        Kill(*t);
    }
}

wxArrayString SshTunnels::Argv(const wxString& sshExe, const TunnelSpec& t, int localPort) {
    wxArrayString a;
    a.Add(sshExe);
    for (const char* s : {"-N", "-T", "-o", "ExitOnForwardFailure=yes", "-o", "ServerAliveInterval=30", "-o",
                          "ServerAliveCountMax=3", "-o", "ConnectTimeout=15"})
        a.Add(s);
    a.Add("-L");
    a.Add(wxString::Format("127.0.0.1:%d:%s:%s", localPort, Bracket(t.dbHost), t.dbPort));
    if (!t.sshPort.empty()) {
        a.Add("-p");
        a.Add(t.sshPort);
    }
    if (!t.sshKey.empty()) {
        a.Add("-i");
        a.Add(t.sshKey);
        a.Add("-o");
        a.Add("IdentitiesOnly=yes");
    }
    if (!t.sshUser.empty()) {
        a.Add("-l");
        a.Add(t.sshUser);
    }
    a.Add("--");  // host yang diawali "-" tidak bisa dibaca sebagai opsi
    a.Add(t.sshHost);
    return a;
}

int SshTunnels::ReadyPort(const TunnelSpec& spec) {
    const wxString key = spec.Key();
    for (auto& t : m_tunnels)
        if (t->key == key && t->ready && t->proc) {
            t->lastUse = Now();
            return t->port;
        }
    return 0;
}

bool SshTunnels::Opening() const {
    for (const auto& t : m_tunnels)
        if (t->proc && !t->ready) return true;
    return false;
}

void SshTunnels::Open(const TunnelSpec& spec, Done done) {
    const wxString key = spec.Key();
    for (auto& t : m_tunnels)
        if (t->key == key && t->proc) {
            if (t->ready) {
                t->lastUse = Now();
                done(true, t->port, wxString());
            } else {
                t->waiters.push_back(std::move(done));
            }
            return;
        }
    const wxString ssh = toolchains::Find("ssh");
    if (ssh.empty()) {
        done(false, 0, "ssh tidak ditemukan. Install: " + toolchains::InstallHint("ssh"));
        return;
    }
    const int port = FreeLocalPort();
    if (port <= 0) {
        done(false, 0, "tidak ada port lokal yang bebas");
        return;
    }
    auto t = std::make_unique<Tunnel>();
    t->spec = spec;
    t->key = key;
    t->port = port;
    t->started = t->lastUse = Now();
    t->proc = new TunnelProcess(this);
    wxExecuteEnv env;
    env.cwd = wxGetHomeDir();
    env.env = shellenv::ChildEnv(AskpassEnv());
    t->pid = ExecArgv(Argv(ssh, spec, port), wxEXEC_ASYNC | wxEXEC_MAKE_GROUP_LEADER | wxEXEC_HIDE_CONSOLE, t->proc, &env);
    if (t->pid <= 0) {
        t->proc->m_owner = nullptr;
        delete t->proc;
        done(false, 0, "gagal menjalankan " + ssh);
        return;
    }
    t->waiters.push_back(std::move(done));
    m_tunnels.push_back(std::move(t));
    Schedule();
}

void SshTunnels::CancelOpening() {
    for (auto& t : m_tunnels)
        if (t->proc && !t->ready) {
            t->cancelled = true;
            Kill(*t);
        }
}

std::string SshTunnels::RecentErrors(const wxString& key) const {
    for (const auto& t : m_tunnels)
        if (t->key == key) return Trim(t->err);
    auto it = LastErrors().find(key);
    return it == LastErrors().end() ? std::string() : Trim(it->second);
}

void SshTunnels::Drain(Tunnel& t) {
    if (!t.proc) return;
    for (wxInputStream* in : {t.proc->GetErrorStream(), t.proc->GetInputStream()}) {
        char buf[2048];
        for (int guard = 0; in && guard < 8 && in->CanRead(); ++guard) {
            in->Read(buf, sizeof buf);
            const size_t n = in->LastRead();
            if (n == 0) break;
            t.err.append(buf, n);
        }
    }
    if (t.err.size() > 4000) t.err.erase(0, t.err.size() - 4000);
}

void SshTunnels::Kill(Tunnel& t) {
    if (t.pid <= 0) return;
#ifdef __WXMSW__
    wxProcess::Kill(t.pid, wxSIGKILL, wxKILL_CHILDREN);
#else
    wxProcess::Kill(t.pid, wxSIGTERM, wxKILL_CHILDREN);
#endif
}

void SshTunnels::Schedule() {
    if (Opening()) m_tick.Start(200);
    else if (!m_tunnels.empty()) m_tick.Start(30000);  // cek idle
    else m_tick.Stop();
}

void SshTunnels::OnTick(wxTimerEvent&) {
    const long long now = Now();
    std::vector<std::function<void()>> notify;  // dipanggil setelah loop: callback boleh membuka tunnel lagi
    for (auto& tp : m_tunnels) {
        Tunnel& t = *tp;
        if (!t.proc) continue;
        Drain(t);
        if (!t.ready) {
            if (Listening(t.port)) {
                t.ready = true;
                t.lastUse = now;
                for (Done& w : t.waiters) notify.push_back([w, port = t.port] { w(true, port, wxString()); });
                t.waiters.clear();
            } else if (now - t.started > kOpenTimeoutMs) {
                t.cancelled = true;
                Kill(t);
                for (Done& w : t.waiters)
                    notify.push_back([w] { w(false, 0, "SSH tunnel belum siap setelah 90 detik."); });
                t.waiters.clear();
            }
        } else if (now - t.lastUse > kIdleMs) {
            Kill(t);  // lama tidak dipakai; OnExit yang membersihkan
        }
    }
    Schedule();
    for (auto& f : notify) f();
}

void SshTunnels::OnExit(void* proc, int status) {
    for (size_t i = 0; i < m_tunnels.size(); ++i) {
        if (m_tunnels[i]->proc != proc) continue;
        std::unique_ptr<Tunnel> t = std::move(m_tunnels[i]);
        m_tunnels.erase(m_tunnels.begin() + static_cast<long>(i));
        Drain(*t);  // stream masih valid di dalam OnTerminate
        t->proc = nullptr;
        LastErrors()[t->key] = t->err;
        Schedule();
        if (!t->waiters.empty()) {  // keluar sebelum siap: login gagal, host salah, port dipakai…
            wxString why = t->cancelled ? wxString("dibatalkan") : wxString::FromUTF8(Trim(t->err));
            if (why.empty()) why = wxString::Format("ssh berhenti (exit %d)", status);
            for (Done& w : t->waiters) w(false, 0, why);
        }
        return;
    }
}
