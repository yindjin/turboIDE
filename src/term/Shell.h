#pragma once
#include "term/Pty.h"

// Shell milik pengguna, dengan `command` dijalankan seolah-olah diketik sendiri di aplikasi terminal: konfigurasi
// shell, alias, dan job control (Ctrl+Z / fg) berlaku, dan setelah program itu selesai kembali ke prompt.
PtyCommand ShellCommand(const wxString& command, const wxString& cwd);
