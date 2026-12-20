#pragma once
#include <wx/string.h>

// Lokasi file milik turboIDE. Semua direktori dibuat saat pertama diminta.
namespace paths {
wxString ConfigDir();                       // turboide.ini
wxString CacheDir();                        // hasil compile, file sementara
wxString CacheSubdir(const wxString& name); // CacheDir()/name
wxString Home();
}
