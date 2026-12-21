#pragma once
#include <wx/stdpaths.h>
#include <wx/string.h>

#include <map>

// git dan ssh yang dijalankan turboIDE tidak punya terminal. Bila perlu bertanya
// (username/token, passphrase key, host key baru), mereka memanggil turboIDE sendiri
// sebagai askpass: App melihat TURBOIDE_ASKPASS=1, menampilkan dialog, mencetak jawaban
// ke stdout, lalu keluar. Jawaban tidak disimpan turboIDE.
inline std::map<wxString, wxString> AskpassEnv() {
    const wxString self = wxStandardPaths::Get().GetExecutablePath();
    return {
        {"GIT_ASKPASS", self},
        {"SSH_ASKPASS", self},
        {"SSH_ASKPASS_REQUIRE", "force"},  // OpenSSH 8.4+: pakai askpass walau tanpa DISPLAY
        {"TURBOIDE_ASKPASS", "1"},
        {"GIT_TERMINAL_PROMPT", "0"},  // jangan menunggu input di terminal yang tidak ada
    };
}
