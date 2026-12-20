#include "util/ShellEnv.h"

#include <wx/filename.h>
#include <wx/tokenzr.h>

#include <chrono>
#include <cstdio>
#include <future>
#include <mutex>
#include <thread>
#include <string>

namespace {

std::once_flag g_once;
std::shared_future<std::string> g_login;

#ifdef __WXMSW__
const wxChar kSep = ';';
#else
const wxChar kSep = ':';
#endif

std::string CaptureLoginPath() {
#ifdef __WXMSW__
    return {};
#else
    // -i -l supaya .zprofile/.zshrc/.bashrc ikut dibaca (Homebrew, nvm, cargo).
    const char* cmd =
        "\"${SHELL:-/bin/zsh}\" -ilc 'printf \"__TURBO_PATH__%s__TURBO_END__\" \"$PATH\"' "
        "</dev/null 2>/dev/null";
    FILE* p = popen(cmd, "r");
    if (!p) return {};
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
    pclose(p);
    const std::string a = "__TURBO_PATH__", b = "__TURBO_END__";
    size_t i = out.find(a), j = out.find(b);
    if (i == std::string::npos || j == std::string::npos || j < i) return {};
    return out.substr(i + a.size(), j - i - a.size());
#endif
}

void AddList(wxArrayString& dirs, const wxString& list) {
    wxStringTokenizer tk(list, wxString(kSep), wxTOKEN_STRTOK);
    while (tk.HasMoreTokens()) {
        wxString d = tk.GetNextToken();
        if (!d.empty() && dirs.Index(d, wxFileName::IsCaseSensitive()) == wxNOT_FOUND) dirs.Add(d);
    }
}

void AddIfExists(wxArrayString& dirs, const wxString& d) {
    if (wxDirExists(d) && dirs.Index(d, wxFileName::IsCaseSensitive()) == wxNOT_FOUND) dirs.Add(d);
}

wxArrayString ExtraDirs() {
    wxArrayString v;
    wxString home = wxGetHomeDir();
#if defined(__WXMSW__)
    AddIfExists(v, home + "\\.cargo\\bin");
    AddIfExists(v, home + "\\.local\\bin");
    wxString appdata;
    if (wxGetEnv("APPDATA", &appdata)) AddIfExists(v, appdata + "\\npm");
    AddIfExists(v, "C:\\xampp\\php");
    AddIfExists(v, "C:\\xampp\\mysql\\bin");
#else
#if defined(__WXOSX__)
    for (const char* d : {"/opt/homebrew/bin", "/opt/homebrew/sbin", "/opt/homebrew/opt/libpq/bin",
                          "/opt/homebrew/opt/mysql-client/bin", "/usr/local/bin",
                          "/Applications/Postgres.app/Contents/Versions/latest/bin"})
        AddIfExists(v, d);
#else
    for (const char* d : {"/usr/local/bin", "/snap/bin"}) AddIfExists(v, d);
#endif
    for (const char* d : {"/.cargo/bin", "/.local/bin", "/.npm-global/bin", "/.bun/bin", "/.claude/local"})
        AddIfExists(v, home + d);
#endif
    return v;
}

}  // namespace

namespace shellenv {

void StartResolve() {
    std::call_once(g_once, [] {
        std::promise<std::string> pr;
        g_login = pr.get_future().share();
        std::thread([p = std::move(pr)]() mutable { p.set_value(CaptureLoginPath()); }).detach();
    });
}

wxArrayString PathDirs() {
    static wxArrayString cached;
    static bool final = false;
    if (final) return cached;
    StartResolve();
    std::string login;
    bool ready = g_login.wait_for(std::chrono::seconds(4)) == std::future_status::ready;
    if (ready) login = g_login.get();
    wxArrayString dirs;
    AddList(dirs, wxString::FromUTF8(login));
    wxString cur;
    wxGetEnv("PATH", &cur);
    AddList(dirs, cur);
    for (const wxString& d : ExtraDirs()) AddIfExists(dirs, d);
    cached = dirs;
    final = ready;
    return cached;
}

wxString Path() {
    wxString out;
    for (const wxString& d : PathDirs()) {
        if (!out.empty()) out += kSep;
        out += d;
    }
    return out;
}

wxEnvVariableHashMap ChildEnv(const std::map<wxString, wxString>& extra) {
    wxEnvVariableHashMap env;
    wxGetEnvMap(&env);
    auto put = [&env](const wxString& key, const wxString& value) {
#ifdef __WXMSW__
        // Nama variabel di Windows tidak case-sensitive ("Path" vs "PATH").
        for (auto it = env.begin(); it != env.end(); ++it)
            if (it->first.IsSameAs(key, false)) { env.erase(it); break; }
#endif
        env[key] = value;
    };
    put("PATH", Path());
    for (const auto& kv : extra) put(kv.first, kv.second);
    return env;
}

}  // namespace shellenv
