#pragma once
#include <wx/string.h>

// API key & password disimpan di keychain OS (Keychain / Credential Manager /
// libsecret), tidak pernah di file INI.
namespace secrets {
bool Available(wxString* why = nullptr);
bool Save(const wxString& service, const wxString& user, const wxString& secret);
bool Load(const wxString& service, wxString* secret, wxString* user = nullptr);
bool Delete(const wxString& service);
}
