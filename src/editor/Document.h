#pragma once
#include "editor/FileIO.h"
#include "lang/Languages.h"

#include <wx/datetime.h>
#include <wx/filename.h>
#include <wx/string.h>

// Satu file yang terbuka. Teksnya hidup di dokumen Scintilla (`sci`); semua
// tab berbagi SATU kontrol editor, jadi berpindah tab = berganti dokumen.
struct Document {
    wxString path;          // kosong = belum pernah disimpan
    wxString untitledName;  // "untitled-1"
    void* sci = nullptr;    // nullptr sampai tab pertama kali dibuka (lazy)
    LangId lang = LangId::Plain;
    int lexerApplied = -1;
    Encoding enc = Encoding::Utf8;
    int eol = 0;
    bool useTabs = false;
    int indent = 4;
    int tabWidth = 0;       // lebar satu tab bila berbeda dari `indent`; 0 = sama
    bool loaded = false;
    bool modified = false;
    bool large = false;     // > 20 MB: tanpa lexer & folding
    bool readOnly = false;  // > 200 MB
    wxDateTime mtime;          // waktu & ukuran di disk saat terakhir dibaca/disimpan:
    long long diskSize = -1;   //   dipakai untuk mendeteksi perubahan dari program lain
    bool reloadFailed = false;  // versi di disk gagal dimuat ulang otomatis: jangan dicoba tiap detik
    int caret = 0, anchor = 0, firstLine = 0, xOffset = 0;
    int pendingLine = -1;

    wxString Name() const { return path.empty() ? untitledName : wxFileName(path).GetFullName(); }
};
