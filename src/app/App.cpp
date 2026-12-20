#include "app/MainFrame.h"
#include "theme/Theme.h"
#include "util/Config.h"
#include "util/Paths.h"
#include "util/Utf8Locale.h"

#include <wx/app.h>
#include <wx/crt.h>
#include <wx/filename.h>
#include <wx/settings.h>
#include <wx/snglinst.h>
#include <wx/utils.h>

#ifndef __WXOSX__
#include <wx/ipc.h>
#endif

#include <cstdlib>
#include <memory>

namespace {

int g_exitCode = 0;

#ifndef __WXOSX__
// Single instance di Windows/Linux: file yang dibuka dari Explorer/file manager
// dikirim ke jendela yang sudah berjalan, bukan membuka proses kedua.
wxString IpcService() {
#ifdef __WXMSW__
    return "turboIDE-" + wxGetUserId();
#else
    return paths::CacheDir() + "/ipc.sock";
#endif
}

class IpcConnection : public wxConnection {
public:
    bool OnExecute(const wxString&, const void* data, size_t size, wxIPCFormat format) override {
        wxArrayString files = wxSplit(GetTextFromData(data, size, format), '\n', 0);
        wxTheApp->CallAfter([files] {
            auto* frame = dynamic_cast<MainFrame*>(wxTheApp->GetTopWindow());
            if (!frame) return;
            wxArrayString real;
            for (const wxString& f : files)
                if (!f.empty()) real.Add(f);
            frame->OpenFiles(real);
            frame->Iconize(false);
            frame->Raise();
        });
        return true;
    }
};

class IpcServer : public wxServer {
public:
    wxConnectionBase* OnAcceptConnection(const wxString& topic) override {
        return topic == "open" ? new IpcConnection : nullptr;
    }
};

bool SendToRunningInstance(const wxArrayString& files) {
    wxClient client;
    std::unique_ptr<wxConnectionBase> conn(client.MakeConnection("localhost", IpcService(), "open"));
    if (!conn) return false;
    wxString payload;
    for (const wxString& f : files) {
        wxFileName fn(f);
        fn.MakeAbsolute();
        payload += fn.GetFullPath() + "\n";
    }
    conn->Execute(payload.empty() ? wxString("\n") : payload);
    conn->Disconnect();
    return true;
}
#endif

}  // namespace

void SetAppExitCode(int code) { g_exitCode = code; }

class TurboApp : public wxApp {
public:
    bool OnInit() override {
        EnsureUtf8Locale();  // setelah GTK init (yang memanggil setlocale sendiri)
        SetAppName("turboIDE");
        SetAppDisplayName("turboIDE");
        SetVendorName("turboIDE");
        config::Init();

        wxArrayString files;
        long selftest = 0;
        for (int i = 1; i < argc; ++i) {
            wxString a = argv[i];
            if (a.StartsWith("-psn")) continue;  // argumen lama dari Finder
            if (a.StartsWith("--selftest-memory")) {
                if (!a.AfterFirst('=').ToLong(&selftest) || selftest <= 0) selftest = 40;
                continue;
            }
            if (a.StartsWith("--selftest-build=")) {
                m_build = a.AfterFirst('=');
                continue;
            }
            if (a.StartsWith("--stdin=")) {
                m_stdin = a.AfterFirst('=');
                continue;
            }
            if (a.StartsWith("--selftest-ai=")) {
                m_aiPrompt = a.AfterFirst('=');
                continue;
            }
            if (a == "--show-ai") {
                m_showAi = true;
                continue;
            }
            if (a.StartsWith("--screenshot=")) {
                m_shot = a.AfterFirst('=');
                continue;
            }
            if (a == "--version") {
                wxPrintf("turboIDE %s\n", TURBO_VERSION);
                fflush(stdout);
                std::exit(0);
            }
            files.Add(a);
        }

#ifndef __WXOSX__
        if (!selftest && m_shot.empty() && m_build.empty() && m_aiPrompt.empty()) {
            m_single = std::make_unique<wxSingleInstanceChecker>("turboIDE-" + wxGetUserId());
            if (m_single->IsAnotherRunning() && SendToRunningInstance(files)) return false;
            m_ipc = std::make_unique<IpcServer>();
            if (!m_ipc->Create(IpcService())) m_ipc.reset();
        }
#endif

        // Tema awal: pilihan terakhir, atau ikut mode OS.
        const wxString pref = config::Str("ui/theme");
        const bool dark = pref == "dark" ? true : pref == "light" ? false : wxSystemSettings::GetAppearance().IsDark();
        theme::SetDark(dark);
#if wxCHECK_VERSION(3, 3, 0)
        SetAppearance(dark ? Appearance::Dark : Appearance::Light);  // MSW: harus sebelum jendela dibuat
#endif
        m_frame = new MainFrame(files);
        m_frame->Show();
        if (!m_pending.empty()) {
            m_frame->OpenFiles(m_pending);
            m_pending.clear();
        }
        if (selftest) m_frame->StartMemorySelfTest(selftest);
        if (m_showAi) m_frame->ShowAiOnStart();
        if (!m_build.empty()) m_frame->StartBuildSelfTest(m_build, m_stdin);
        if (!m_aiPrompt.empty()) m_frame->StartAiSelfTest(m_aiPrompt);
        if (!m_shot.empty()) m_frame->StartScreenshot(m_shot);
        return true;
    }

    int OnRun() override {
        int rc = wxApp::OnRun();
        return g_exitCode ? g_exitCode : rc;
    }

    int OnExit() override {
#ifndef __WXOSX__
        m_ipc.reset();
        m_single.reset();
#endif
        config::Flush();
        return wxApp::OnExit();
    }

#ifdef __WXOSX__
    void MacOpenFiles(const wxArrayString& files) override {
        if (m_frame) m_frame->OpenFiles(files);
        else m_pending = files;
    }
    void MacReopenApp() override {
        if (m_frame) m_frame->Raise();
    }
#endif

private:
    MainFrame* m_frame = nullptr;
    wxArrayString m_pending;
    wxString m_shot, m_build, m_stdin, m_aiPrompt;
    bool m_showAi = false;
#ifndef __WXOSX__
    std::unique_ptr<wxSingleInstanceChecker> m_single;
    std::unique_ptr<IpcServer> m_ipc;
#endif
};

wxIMPLEMENT_APP(TurboApp);
