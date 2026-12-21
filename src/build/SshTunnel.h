#pragma once
#include <wx/arrstr.h>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

struct SqlConn;

// Alamat tunnel: server SSH dan database dilihat dari server SSH itu.
struct TunnelSpec {
    wxString sshHost, sshPort, sshUser, sshKey;
    wxString dbHost, dbPort;
    static TunnelSpec From(const SqlConn& c);
    wxString Key() const;
    wxString Label() const;  // "user@host:22 → db:3306"
};

// SSH tunnel (ssh -N -L) untuk koneksi database, lewat OpenSSH yang terpasang. ssh
// berjalan sebagai proses terpisah; turboIDE hanya memegang PID-nya. Tunnel dipakai ulang
// selama hidup, ditutup bila 15 menit tidak dipakai atau saat aplikasi keluar.
// Pertanyaan ssh (passphrase key, password, host key baru) dijawab lewat askpass turboIDE.
class SshTunnels : public wxEvtHandler {
public:
    using Done = std::function<void(bool ok, int port, const wxString& error)>;

    SshTunnels();
    ~SshTunnels() override;

    int ReadyPort(const TunnelSpec& spec);  // >0 = siap (sekaligus memperpanjang masa idle)
    void Open(const TunnelSpec& spec, Done done);
    bool Opening() const;
    void CancelOpening();
    std::string RecentErrors(const wxString& key) const;  // stderr ssh terakhir, untuk diagnosis

    static wxArrayString Argv(const wxString& sshExe, const TunnelSpec& spec, int localPort);
    void OnExit(void* proc, int status);  // dipanggil proses ssh saat berhenti

private:
    struct Tunnel;
    void OnTick(wxTimerEvent&);
    void Drain(Tunnel& t);
    void Finish(Tunnel& t, bool ok, const wxString& error);
    void Kill(Tunnel& t);
    void Schedule();

    std::vector<std::unique_ptr<Tunnel>> m_tunnels;
    wxTimer m_tick;
};
