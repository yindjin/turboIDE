#pragma once
#include <wx/arrstr.h>
#include <wx/string.h>
#include <wx/utils.h>

#include <map>

// PATH untuk mencari compiler & CLI. Aplikasi GUI di macOS (dan banyak desktop
// Linux) tidak mewarisi PATH dari shell, jadi PATH login shell diambil sekali
// di thread latar lalu digabung dengan PATH proses + folder umum.
namespace shellenv {
void StartResolve();
wxString Path();
wxArrayString PathDirs();
wxEnvVariableHashMap ChildEnv(const std::map<wxString, wxString>& extra = {});
}
