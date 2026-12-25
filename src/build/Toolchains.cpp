#include "build/Toolchains.h"

#include "util/Config.h"
#include "util/ShellEnv.h"

#include <wx/filename.h>

#include <map>

namespace {

std::map<wxString, wxString> g_cache;

std::vector<wxString> Candidates(const wxString& key) {
#ifdef __WXMSW__
    if (key == "python") return {"py", "python", "python3"};
#else
    if (key == "python") return {"python3", "python"};
#endif
    if (key == "mysql") return {"mysql", "mariadb"};
    return {key};
}

#ifdef __WXMSW__
// Git Bash. bash.exe di folder Windows dan WindowsApps adalah milik WSL, yang tidak mengenal "C:\…".
wxString GitBash() {
    wxArrayString dirs;
    const wxFileName git(toolchains::FindExecutable("git"));  // …\Git\cmd\git.exe
    if (git.IsOk() && git.GetDirCount() > 0) {
        wxFileName root = git;
        root.RemoveLastDir();
        dirs.Add(root.GetPath() + "\\bin");
    }
    for (const char* name : {"ProgramFiles", "ProgramW6432", "LOCALAPPDATA"}) {
        wxString base;
        if (wxGetEnv(name, &base)) dirs.Add(base + (wxString(name) == "LOCALAPPDATA" ? "\\Programs" : "") + "\\Git\\bin");
    }
    wxString windows;
    wxGetEnv("SystemRoot", &windows);
    for (const wxString& d : shellenv::PathDirs())
        if (!d.Lower().Contains("windowsapps") && (windows.empty() || !d.Lower().StartsWith(windows.Lower()))) dirs.Add(d);
    for (const wxString& d : dirs)
        if (wxFileName::FileExists(d + "\\bash.exe")) return d + "\\bash.exe";
    return {};
}
#endif

}  // namespace

namespace toolchains {

#if defined(__WXOSX__)
constexpr const char* kGitHint = "xcode-select --install (atau brew install git)";
constexpr const char* kSshHint = "sudah ada di macOS";
constexpr const char* kBashHint = "sudah ada di macOS";
#elif defined(__WXMSW__)
constexpr const char* kGitHint = "Git for Windows (git-scm.com), sudah termasuk Git Credential Manager";
constexpr const char* kSshHint = "Settings › Apps › Optional features › OpenSSH Client";
constexpr const char* kBashHint = "Git for Windows (git-scm.com), sudah termasuk Git Bash";
#else
constexpr const char* kGitHint = "paket git (mis. sudo apt install git)";
constexpr const char* kSshHint = "paket openssh-client";
constexpr const char* kBashHint = "paket bash";
#endif

const std::vector<Tool>& Known() {
    static const std::vector<Tool> tools = {
        {"javac", "javac (Java compiler)", "JDK 17+ (mis. Temurin)"},
        {"java", "java (Java runtime)", "JDK 17+ (mis. Temurin)"},
        {"mvn", "Maven (mvn)", "Apache Maven, atau sertakan mvnw di proyek"},
        {"gradle", "Gradle", "Gradle, atau sertakan gradlew di proyek"},
        {"ant", "Apache Ant", "Apache Ant"},
        {"python", "Python 3", "Python 3"},
        {"php", "PHP", "PHP 8+"},
        {"node", "Node.js", "Node.js"},
        {"cargo", "Cargo (Rust)", "Rust via rustup"},
        {"rustc", "rustc (Rust)", "Rust via rustup"},
        {"flutter", "Flutter SDK", "Flutter SDK (flutter.dev)"},
        {"dart", "Dart SDK", "Dart SDK (dart.dev) — sudah termasuk di Flutter SDK"},
        {"bash", "Bash (skrip shell)", kBashHint},
        {"mysql", "MySQL client", "MySQL/MariaDB client"},
        {"psql", "PostgreSQL client (psql)", "PostgreSQL client"},
        {"claude", "Claude Code CLI", "npm install -g @anthropic-ai/claude-code"},
        {"codex", "OpenAI Codex CLI", "npm install -g @openai/codex"},
        {"gemini", "Gemini CLI", "npm install -g @google/gemini-cli"},
        {"git", "Git", kGitHint},
        {"ssh", "OpenSSH client (SSH tunnel database)", kSshHint},
    };
    return tools;
}

wxString InstallHint(const wxString& key) {
    for (const Tool& t : Known())
        if (key == t.key) return t.installHint;
    return key;
}

wxString Override(const wxString& key) { return config::Str("tools/" + key); }

void SetOverride(const wxString& key, const wxString& path) {
    config::Set("tools/" + key, path);
    Invalidate();
}

void Invalidate() { g_cache.clear(); }

namespace {
std::map<wxString, bool>& MariaCache() {
    static std::map<wxString, bool> cache;
    return cache;
}
}  // namespace

bool IsMariaDbClient(const wxString& exe) {
    auto it = MariaCache().find(exe);
    if (it != MariaCache().end()) return it->second;
    bool maria = wxFileName(exe).GetName().Lower().Contains("mariadb");
    if (!maria) {
        wxArrayString out, err;
        wxExecute("\"" + exe + "\" --version", out, err, wxEXEC_SYNC | wxEXEC_NOEVENTS | wxEXEC_HIDE_CONSOLE);
        for (const wxString& l : out) maria |= l.Contains("MariaDB");
    }
    return MariaCache()[exe] = maria;
}

void SetMariaDbClient(const wxString& exe, bool mariadb) { MariaCache()[exe] = mariadb; }

wxString FindExecutable(const wxString& name) {
    if (wxFileName(name).IsAbsolute()) return wxFileName::IsFileExecutable(name) ? name : wxString();
#ifdef __WXMSW__
    const wxString exts[] = {".exe", ".cmd", ".bat", ""};
#else
    const wxString exts[] = {""};
#endif
    for (const wxString& dir : shellenv::PathDirs())
        for (const wxString& ext : exts) {
            wxString p = dir + wxFileName::GetPathSeparator() + name + ext;
            if (wxFileName::FileExists(p) && wxFileName::IsFileExecutable(p)) return p;
        }
    return {};
}

wxString Find(const wxString& key) {
    auto it = g_cache.find(key);
    if (it != g_cache.end()) return it->second;
    wxString found;
    wxString ov = Override(key);
    if (!ov.empty() && wxFileName::FileExists(ov)) found = ov;
    if (found.empty() && (key == "java" || key == "javac")) {
        wxString home;
        if (wxGetEnv("JAVA_HOME", &home) && !home.empty()) {
            wxString p = home + wxFileName::GetPathSeparator() + "bin" + wxFileName::GetPathSeparator() + key;
#ifdef __WXMSW__
            p += ".exe";
#endif
            if (wxFileName::FileExists(p)) found = p;
        }
    }
#ifdef __WXMSW__
    if (found.empty() && key == "bash") found = GitBash();
    if (key == "bash") return found.empty() ? found : g_cache[key] = found;
#endif
    for (const wxString& name : Candidates(key)) {
        if (!found.empty()) break;
        found = FindExecutable(name);
    }
    if (!found.empty()) g_cache[key] = found;  // hanya hasil positif yang di-cache
    return found;
}

}  // namespace toolchains
