#include "term/Shell.h"

#include "util/ShellEnv.h"

#include <wx/filename.h>

#ifndef __WXMSW__
#include <pwd.h>
#include <unistd.h>
#endif

namespace {

// Lingkungan sesi terminal: tanpa jejak terminal lain yang mungkin dipakai untuk menjalankan turboIDE.
wxEnvVariableHashMap TerminalEnv() {
    wxEnvVariableHashMap env = shellenv::ChildEnv({{"COLORTERM", "truecolor"},
                                                   {"TERM_PROGRAM", "turboIDE"},
                                                   {"TERM_PROGRAM_VERSION", TURBO_VERSION}});
    const bool insideClaude = env.count("CLAUDECODE") > 0;
    const auto drop = [insideClaude](const wxString& name) {
        for (const char* s : {"NO_COLOR", "FORCE_COLOR", "TERM_SESSION_ID", "TMUX", "TMUX_PANE", "STY", "VTE_VERSION",
                              "WT_SESSION", "WT_PROFILE_ID", "ZED_TERM", "TERMINAL_EMULATOR", "INSIDE_EMACS", "SHLVL",
                              "COLUMNS", "LINES"})
            if (name == s) return true;
        for (const char* s : {"VSCODE_", "ITERM_", "LC_TERMINAL", "KITTY_", "KONSOLE_", "WEZTERM_", "GHOSTTY_", "ALACRITTY_"})
            if (name.StartsWith(s)) return true;
        return insideClaude && name.StartsWith("CLAUDE");
    };
    for (auto it = env.begin(); it != env.end();)
        if (drop(it->first)) it = env.erase(it);
        else ++it;
#ifdef __WXMSW__
    // cmd.exe mencari program di folder kerja lebih dulu: claude.cmd titipan di repo hasil clone akan ikut jalan.
    env["NoDefaultCurrentDirectoryInExePath"] = "1";
#else
    env["TERM"] = "xterm-256color";
#endif
#ifdef __WXOSX__
    // Aplikasi yang dibuka dari Finder tidak punya locale; Terminal macOS juga mengisinya sendiri.
    if (!env.count("LANG") && !env.count("LC_ALL") && !env.count("LC_CTYPE")) env["LANG"] = "en_US.UTF-8";
#endif
    return env;
}

}  // namespace

PtyCommand ShellCommand(const wxString& command, const wxString& cwd) {
    PtyCommand c;
    c.cwd = cwd;
    c.env = TerminalEnv();
    wxString shell;
#ifdef __WXMSW__
    if (!wxGetEnv("COMSPEC", &shell) || !wxFileName::FileExists(shell)) shell = "cmd.exe";
    c.argv.Add(shell);
    if (!command.empty()) {
        // /s: kutip terluar selalu dilepas, jadi path berspasi pun aman. "echo on" karena claude.cmd buatan npm
        // mematikannya: tanpa itu prompt sesudahnya bisa tidak tampil dan terminalnya terlihat macet.
        c.argv.Add("/s /k");
        c.argv.Add("\"" + command + " & echo on\"");
    }
#else
    if (!wxGetEnv("SHELL", &shell) || !wxFileName::IsFileExecutable(shell)) {
        const passwd* pw = getpwuid(getuid());
        shell = pw && pw->pw_shell ? wxString::FromUTF8(pw->pw_shell) : wxString();
        if (!wxFileName::IsFileExecutable(shell)) shell = "/bin/sh";
    }
    c.argv.Add(shell);
#ifdef __WXOSX__
    c.login = true;
#endif
    if (!command.empty()) c.typed = command.utf8_string() + "\r";
#endif
    return c;
}
