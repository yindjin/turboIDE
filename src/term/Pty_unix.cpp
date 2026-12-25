#include "term/Pty.h"

#include <wx/event.h>
#include <wx/evtloop.h>
#include <wx/evtloopsrc.h>
#include <wx/timer.h>

#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __WXGTK__
#include <glib.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace {

constexpr size_t kReadCap = 256 * 1024;  // per kejadian, supaya UI tetap kebagian waktu saat keluaran deras

// Dipakai bersama thread yang menunggu shell selesai; hidup lebih lama daripada Pty bila perlu.
struct Child {
    std::mutex lock;
    pid_t pid = 0;
    wxEvtHandler* owner = nullptr;  // nullptr = terminalnya sudah ditutup
    std::function<void()> exited;
};

// Berjalan di antara fork dan exec: hanya fungsi yang async-signal-safe.
[[noreturn]] void ExecChild(int tty, const char* dir, const char* exe, char* const argv[], char* const envp[], int maxFd) {
    setsid();
    ioctl(tty, TIOCSCTTY, 0);
    for (int fd = 0; fd < 3; ++fd) dup2(tty, fd);
    bool closed = false;
#ifdef SYS_close_range
    closed = syscall(SYS_close_range, 3u, ~0u, 0u) == 0;
#endif
    if (!closed)
        for (int fd = 3; fd < maxFd; ++fd) close(fd);
    struct sigaction sa = {};
    sa.sa_handler = SIG_DFL;
    for (int s = 1; s < NSIG; ++s) sigaction(s, &sa, nullptr);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    const char* bad = dir;
    if (chdir(dir) == 0) {
        execve(exe, argv, envp);
        bad = exe;
    }
    for (const char* s : {"turboIDE: tidak bisa membuka ", bad, "\r\n"}) (void)!write(2, s, strlen(s));
    _exit(127);
}

#ifdef __WXGTK__
// Sumber kejadian GLib untuk keluaran terminal. Selama wx menunggu isi clipboard ia tidak pernah siap: saat itu wx
// melayani kejadian sampai habis, jadi keluaran yang tidak habis-habis akan membekukan seluruh aplikasi.
// (g_source_add_unix_fd tidak bisa dipakai: GLib menganggapnya siap apa pun jawaban FdReady.)
struct FdSource {
    GSource base;
    GPollFD fd;
};
gboolean FdReady(GSource* s) {
    const wxEventLoopBase* loop = wxEventLoopBase::GetActive();
    return reinterpret_cast<FdSource*>(s)->fd.revents != 0 && !(loop && loop->IsYielding());
}
gboolean FdDispatch(GSource*, GSourceFunc read, gpointer impl) { return read(impl); }
GSourceFuncs g_fdSource = {nullptr, FdReady, FdDispatch, nullptr, nullptr, nullptr};
#endif

}  // namespace

struct Pty::Impl : wxEvtHandler, wxEventLoopSourceHandler {
    explicit Impl(Pty* p) : self(p), retry(this) {
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Flush(); });
    }
    ~Impl() override { Close(); }

    void OnReadWaiting() override {
        char buf[16384];
        for (size_t total = 0; total < kReadCap;) {
            const ssize_t n = read(master, buf, sizeof buf);
            if (n > 0) {
                total += static_cast<size_t>(n);
                if (self->onData) self->onData(buf, static_cast<size_t>(n));
            } else if (n < 0 && errno == EAGAIN) {
                return;
            } else if (n == 0 || errno != EINTR) {
                Unwatch();  // semua program di dalamnya sudah melepas terminal ini
                return;
            }
        }
    }
    void OnWriteWaiting() override {}
    void OnExceptionWaiting() override {}

    // Selama keluaran mengalir tanpa henti, ketikan, menu, dan gambar ulang harus tetap didahulukan. Di GTK sumber
    // buatan wx berprioritas sama dengan masukan, jadi di sana dipasang sendiri, setara dengan tugas idle wx.
    void Watch() {
#ifdef __WXGTK__
        const GSourceFunc read = [](gpointer impl) -> gboolean {
            static_cast<Impl*>(impl)->OnReadWaiting();
            return G_SOURCE_CONTINUE;
        };
        GSource* s = g_source_new(&g_fdSource, sizeof(FdSource));
        GPollFD& fd = reinterpret_cast<FdSource*>(s)->fd;
        fd = {master, G_IO_IN | G_IO_HUP | G_IO_ERR, 0};
        g_source_add_poll(s, &fd);
        g_source_set_priority(s, G_PRIORITY_LOW);
        g_source_set_callback(s, read, this, nullptr);
        source = g_source_attach(s, nullptr);
        g_source_unref(s);
#else
        source.reset(wxEventLoopBase::AddSourceForFD(master, this, wxEVENT_SOURCE_INPUT));
#endif
    }
    void Unwatch() {
#ifdef __WXGTK__
        if (source) g_source_remove(source);
        source = 0;
#else
        source.reset();
#endif
    }

    void Flush() {
        while (sent < out.size()) {
            const ssize_t n = write(master, out.data() + sent, out.size() - sent);
            if (n > 0) {
                sent += static_cast<size_t>(n);
            } else if (n < 0 && errno == EAGAIN) {
                retry.StartOnce(2);  // antrean kernel penuh: programnya belum membaca
                return;
            } else if (n == 0 || errno != EINTR) {
                break;
            }
        }
        out.clear();
        sent = 0;
    }

    void Exited() {
        if (source) OnReadWaiting();  // sisa keluaran terakhir
        Close();
        if (self->onExit) self->onExit();
    }

    void Close() {
        retry.Stop();
        Unwatch();
        if (child) {
            std::lock_guard<std::mutex> g(child->lock);
            child->owner = nullptr;
        }
        child.reset();
        if (master >= 0) close(master);  // kernel mengirim SIGHUP ke shell, lalu shell ke program di dalamnya
        master = -1;
        out.clear();
        sent = 0;
    }

    Pty* self;
    int master = -1;
#ifdef __WXGTK__
    guint source = 0;
#else
    std::unique_ptr<wxEventLoopSource> source;
#endif
    std::shared_ptr<Child> child;
    std::string out;  // ketikan yang belum diterima kernel
    size_t sent = 0;
    wxTimer retry;
};

Pty::Pty() : m(new Impl(this)) {}
Pty::~Pty() = default;

bool Pty::Start(const PtyCommand& c, int cols, int rows, wxString* err) {
    m->Close();
    const auto fail = [&](const wxString& what) {
        *err = what + ": " + wxString::FromUTF8(strerror(errno));
        m->Close();
        return false;
    };
    m->master = posix_openpt(O_RDWR | O_NOCTTY);
    if (m->master < 0 || grantpt(m->master) != 0 || unlockpt(m->master) != 0) return fail("Gagal membuat terminal");
    const char* name = ptsname(m->master);
    const int tty = name ? open(name, O_RDWR | O_NOCTTY) : -1;
    if (tty < 0) return fail("Gagal membuka terminal");
    fcntl(m->master, F_SETFD, FD_CLOEXEC);
    fcntl(m->master, F_SETFL, O_NONBLOCK);
    termios t;
    if (tcgetattr(tty, &t) == 0) {
        t.c_iflag |= IUTF8;  // Backspace di mode baris menghapus satu karakter utuh
        tcsetattr(tty, TCSANOW, &t);
    }
    Resize(cols, rows);

    // Semua string disiapkan sebelum fork.
    std::vector<std::string> args, vars;
    for (const wxString& a : c.argv) args.push_back(a.utf8_string());
    const std::string exe = args[0], dir = c.cwd.utf8_string();
    if (c.login) args[0] = "-" + exe.substr(exe.rfind('/') + 1);
    for (const auto& kv : c.env) vars.push_back((kv.first + "=" + kv.second).utf8_string());
    std::vector<char*> argv, envp;
    for (std::string& s : args) argv.push_back(&s[0]);
    for (std::string& s : vars) envp.push_back(&s[0]);
    argv.push_back(nullptr);
    envp.push_back(nullptr);
    const int maxFd = static_cast<int>(std::max(256L, std::min(65536L, sysconf(_SC_OPEN_MAX))));

    const pid_t pid = fork();
    if (pid == 0) ExecChild(tty, dir.c_str(), exe.c_str(), argv.data(), envp.data(), maxFd);
    close(tty);
    if (pid < 0) return fail("Gagal menjalankan " + c.argv[0]);

    auto child = std::make_shared<Child>();
    child->pid = pid;
    child->owner = m.get();
    child->exited = [impl = m.get()] { impl->Exited(); };
    m->child = child;
    std::thread([child] {
        int status;
        while (waitpid(child->pid, &status, 0) < 0 && errno == EINTR) {}
        std::lock_guard<std::mutex> g(child->lock);
        if (child->owner) child->owner->CallAfter(child->exited);
    }).detach();
    m->Watch();
    return true;
}

void Pty::Write(const std::string& data) {
    if (m->master < 0) return;
    m->out += data;
    m->Flush();
}

void Pty::Resize(int cols, int rows) {
    winsize w = {};
    w.ws_col = static_cast<unsigned short>(cols);
    w.ws_row = static_cast<unsigned short>(rows);
    if (m->master >= 0) ioctl(m->master, TIOCSWINSZ, &w);  // programnya menerima SIGWINCH
}

bool Pty::Running() const { return m->child != nullptr; }

bool Pty::Busy() const { return Running() && tcgetpgrp(m->master) != m->child->pid; }

Pty::Input Pty::Reading() const {
    termios t;
    if (!Running() || Busy() || tcgetattr(m->master, &t) != 0) return Input::Program;
    if (!(t.c_lflag & ICANON)) return Input::Editor;
    return t.c_lflag & ECHO ? Input::Line : Input::Program;  // tanpa echo: sedang menunggu password
}
