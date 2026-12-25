#include "term/Pty.h"

#include <wx/app.h>
#include <wx/msw/wrapwin.h>
#include <wx/timer.h>
#include <tlhelp32.h>

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace {

constexpr size_t kPendingCap = 1024 * 1024;  // keluaran yang menunggu UI; lebih dari ini program ikut melambat

// ConPTY ada sejak Windows 10 1809, jadi dicari saat jalan: di Windows lama turboIDE tetap bisa dibuka.
using Console = void*;
struct ConPty {
    HRESULT(WINAPI* create)(COORD, HANDLE, HANDLE, DWORD, Console*) = nullptr;
    HRESULT(WINAPI* resize)(Console, COORD) = nullptr;
    void(WINAPI* close)(Console) = nullptr;

    ConPty() {
        HMODULE k = GetModuleHandleW(L"kernel32.dll");
        Load(k, "CreatePseudoConsole", &create);
        Load(k, "ResizePseudoConsole", &resize);
        Load(k, "ClosePseudoConsole", &close);
    }
    template <class F>
    static void Load(HMODULE m, const char* name, F* f) {
        *f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name)));
    }
    bool Ok() const { return create && resize && close; }
};

const ConPty& Api() {
    static const ConPty api;
    return api;
}

COORD Size(int cols, int rows) {
    const auto clamp = [](int v) { return static_cast<SHORT>(std::max(1, std::min(v, 32767))); };
    return {clamp(cols), clamp(rows)};
}

// Dipakai bersama UI, thread pembaca, dan thread penunggu; hidup sampai yang terakhir selesai.
struct Session {
    std::mutex lock;
    std::condition_variable room;
    std::string pending;     // keluaran yang belum diambil UI
    bool posted = false;     // UI sudah dipanggil untuk mengambilnya
    bool ended = false;      // terminal sudah tutup; tidak ada keluaran lagi
    bool unlimited = false;  // pembaca tidak boleh menunggu UI (UI sedang menulis, atau sesi ditutup)
    bool dropped = false;    // terminalnya sudah ditutup atau diganti; hanya diubah di thread UI
    Console console = nullptr;
    HANDLE in = nullptr, out = nullptr, process = nullptr;
    DWORD pid = 0;

    ~Session() {
        for (HANDLE h : {in, out, process})
            if (h) CloseHandle(h);
    }
    void Unlimited(bool on) {
        {
            std::lock_guard<std::mutex> g(lock);
            unlimited = on;
        }
        room.notify_all();
    }
    // Menunggu sampai semua program di dalamnya terputus, jadi tidak pernah dipanggil di thread UI.
    void Shut() {
        Console c = nullptr;
        {
            std::lock_guard<std::mutex> g(lock);
            std::swap(c, console);
        }
        if (c) Api().close(c);
    }
};

wxString LastError(const wxString& what) { return what + ": " + wxSysErrorMsgStr(); }

std::wstring EnvBlock(const wxEnvVariableHashMap& env) {
    std::vector<std::wstring> vars;
    for (const auto& v : env) vars.push_back((v.first + "=" + v.second).ToStdWstring());
    std::sort(vars.begin(), vars.end(),
              [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    std::wstring block;
    for (const std::wstring& v : vars) block += v + L'\0';
    return block + L'\0';
}

}  // namespace

struct Pty::Impl {
    explicit Impl(Pty* p) : pty(p) {
        next.Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
            if (s) Deliver(s);
        });
    }
    Pty* pty;
    std::shared_ptr<Session> s;
    wxTimer next;

    void Drop() {
        next.Stop();
        if (!s) return;
        {
            std::lock_guard<std::mutex> g(s->lock);
            s->dropped = s->unlimited = true;
        }
        s->room.notify_all();
        std::thread([old = s] { old->Shut(); }).detach();
        s.reset();
    }

    // Di thread UI. Selama keluaran mengalir, giliran berikutnya lewat timer: pesan timer dilayani paling akhir, jadi
    // ketikan, mouse, dan gambar tetap didahulukan sederas apa pun keluarannya.
    void Deliver(const std::shared_ptr<Session>& from) {
        std::string data;
        bool ended;
        {
            std::lock_guard<std::mutex> g(from->lock);
            data.swap(from->pending);
            ended = from->ended;
            if (data.empty()) from->posted = false;
        }
        from->room.notify_all();
        if (!data.empty() && pty->onData) pty->onData(data.data(), data.size());
        if (from->dropped) return;
        if (!ended) {
            if (!data.empty()) next.StartOnce(5);
            return;
        }
        s.reset();
        if (pty->onExit) pty->onExit();
    }

    void Read(const std::shared_ptr<Session>& from) {  // di thread pembaca: `this` hanya dititipkan ke UI
        std::vector<char> buf(64 * 1024);
        for (bool more = true; more;) {
            DWORD n = 0;
            more = ReadFile(from->out, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr) && n > 0;
            std::unique_lock<std::mutex> g(from->lock);
            from->room.wait(g, [&] { return from->unlimited || from->pending.size() < kPendingCap; });
            if (from->dropped) continue;  // tetap dibaca sampai habis supaya konsolnya bisa ditutup
            from->pending.append(buf.data(), n);
            from->ended = !more;
            if (from->posted) continue;
            from->posted = true;
            wxTheApp->CallAfter([this, from] {
                if (!from->dropped) Deliver(from);
            });
        }
    }
};

Pty::Pty() : m(new Impl(this)) {}

Pty::~Pty() { m->Drop(); }

bool Pty::Start(const PtyCommand& c, int cols, int rows, wxString* err) {
    m->Drop();
    if (!Api().Ok()) {
        *err = "Terminal di turboIDE memerlukan Windows 10 versi 1809 atau yang lebih baru";
        return false;
    }
    auto s = std::make_shared<Session>();
    HANDLE inRead = nullptr, outWrite = nullptr;
    const auto closeOurEnds = [&] {
        if (inRead) CloseHandle(inRead);
        if (outWrite) CloseHandle(outWrite);
    };
    if (!CreatePipe(&inRead, &s->in, nullptr, 256 * 1024) || !CreatePipe(&s->out, &outWrite, nullptr, 256 * 1024)) {
        *err = LastError("CreatePipe");
        closeOurEnds();
        return false;
    }
    const HRESULT hr = Api().create(Size(cols, rows), inRead, outWrite, 0, &s->console);
    if (FAILED(hr)) {
        *err = wxString::Format("CreatePseudoConsole: 0x%08lx", static_cast<unsigned long>(hr));
        closeOurEnds();
        return false;
    }

    constexpr DWORD_PTR kPseudoConsole = 0x00020016;  // PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
    SIZE_T need = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &need);
    std::vector<char> attributes(std::max<size_t>(need, 1));
    STARTUPINFOEXW si = {};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;  // bukan mewarisi stdio turboIDE yang mungkin dialihkan
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    std::wstring line = (c.argv[0].Contains(" ") ? "\"" + c.argv[0] + "\"" : c.argv[0]).ToStdWstring();
    for (size_t i = 1; i < c.argv.size(); ++i) line += L" " + c.argv[i].ToStdWstring();  // sudah siap pakai (Shell.cpp)
    std::wstring env = EnvBlock(c.env);
    const std::wstring cwd = c.cwd.ToStdWstring();
    PROCESS_INFORMATION pi = {};
    // "Abaikan Ctrl+C" dari program yang membuka turboIDE ikut diwariskan ke shell; di terminal ini Ctrl+C harus bekerja.
    SetConsoleCtrlHandler(nullptr, FALSE);
    const bool listed = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &need);
    const bool ok = listed &&
                    UpdateProcThreadAttribute(si.lpAttributeList, 0, kPseudoConsole, s->console, sizeof s->console, nullptr, nullptr) &&
                    CreateProcessW(nullptr, &line[0], nullptr, nullptr, FALSE,
                                   EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, &env[0], cwd.c_str(),
                                   &si.StartupInfo, &pi);
    if (!ok) *err = LastError(c.argv[0]);
    if (listed) DeleteProcThreadAttributeList(si.lpAttributeList);
    closeOurEnds();
    if (!ok) {
        std::thread([s] { s->Shut(); }).detach();
        return false;
    }
    CloseHandle(pi.hThread);
    s->process = pi.hProcess;
    s->pid = pi.dwProcessId;
    m->s = s;
    std::thread([impl = m.get(), s] { impl->Read(s); }).detach();
    // Setelah shell selesai, menutup konsolnya mengeluarkan sisa layar lalu mengakhiri pembaca.
    std::thread([s] {
        WaitForSingleObject(s->process, INFINITE);
        s->Shut();
    }).detach();
    return true;
}

void Pty::Write(const std::string& data) {
    const auto s = m->s;
    if (!s) return;
    // conhost bisa berhenti membaca masukan selama keluarannya tertahan, jadi pembaca dibebaskan dulu.
    s->Unlimited(true);
    for (size_t done = 0; done < data.size();) {
        DWORD n = 0;
        if (!WriteFile(s->in, data.data() + done, static_cast<DWORD>(std::min<size_t>(data.size() - done, 65536)), &n, nullptr)) break;
        done += n;
    }
    s->Unlimited(false);
}

void Pty::Resize(int cols, int rows) {
    if (!m->s) return;
    std::lock_guard<std::mutex> g(m->s->lock);
    if (m->s->console) Api().resize(m->s->console, Size(cols, rows));
}

bool Pty::Running() const { return m->s != nullptr; }

bool Pty::Busy() const {
    if (!m->s) return false;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W e = {};
    e.dwSize = sizeof e;
    bool child = false;
    for (BOOL more = Process32FirstW(snap, &e); more && !child; more = Process32NextW(snap, &e))
        child = e.th32ParentProcessID == m->s->pid;
    CloseHandle(snap);
    return child;
}

Pty::Input Pty::Reading() const { return Input::Program; }  // perintahnya diberikan lewat argumen cmd.exe
