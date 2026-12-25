#pragma once
#include <wx/datetime.h>
#include <wx/string.h>

#include <string>

enum class Encoding { Utf8, Utf8Bom, Utf16LE, Utf16BE, Latin1 };
const char* EncodingName(Encoding e);

struct LoadedFile {
    std::string utf8;
    Encoding enc = Encoding::Utf8;
    int eol = 0;  // wxSTC_EOL_*
    bool binary = false;
};

bool ReadTextFile(const wxString& path, LoadedFile* out, wxString* err);
bool WriteTextFile(const wxString& path, const char* utf8, size_t len, Encoding enc, wxString* err);
bool IsValidUtf8(const char* p, size_t n);
wxDateTime FileMTime(const wxString& path);
long long FileSize(const wxString& path);
// Waktu-ubah folder: berganti setiap ada isinya yang dibuat, dihapus, atau diganti nama. -1 = tidak ada.
long long DirStamp(const wxString& path);
int DetectEol(const char* p, size_t n);
wxString RealPath(const wxString& path);  // ikuti symlink (Unix); path apa adanya bila gagal
