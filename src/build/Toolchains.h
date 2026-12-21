#pragma once
#include <wx/arrstr.h>
#include <wx/string.h>

#include <vector>

// Compiler & CLI tidak dibundel: dicari di PATH (lihat ShellEnv) saat pertama
// dipakai, atau memakai path override dari Settings › Tools.
namespace toolchains {

struct Tool {
    const char* key;
    const char* label;
    const char* installHint;
};
const std::vector<Tool>& Known();

wxString Find(const wxString& key);  // path lengkap, "" bila tidak ada
wxString Override(const wxString& key);
void SetOverride(const wxString& key, const wxString& path);
void Invalidate();
wxString InstallHint(const wxString& key);
wxString FindExecutable(const wxString& name);  // cari nama apa pun di PATH
// Klien "mysql" bisa milik MySQL atau MariaDB; opsi SSL keduanya berbeda.
// Dicek sekali lewat `--version`, hasilnya di-cache per executable.
bool IsMariaDbClient(const wxString& exe);
void SetMariaDbClient(const wxString& exe, bool mariadb);  // untuk uji

}  // namespace toolchains
