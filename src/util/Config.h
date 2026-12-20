#pragma once
#include <wx/fileconf.h>

// Satu file INI kecil (tanpa database). Kunci memakai path gaya "grup/kunci".
namespace config {
void Init();
wxFileConfig& Get();
wxString Str(const wxString& key, const wxString& def = wxString());
long Int(const wxString& key, long def = 0);
bool Bool(const wxString& key, bool def = false);
void Set(const wxString& key, const wxString& value);
void SetInt(const wxString& key, long value);
void SetBool(const wxString& key, bool value);
void Flush();
}
