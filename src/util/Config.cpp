#include "util/Config.h"

#include "util/Paths.h"

#include <wx/filename.h>

namespace {
wxFileConfig* g_cfg = nullptr;
}

namespace config {

void Init() {
    if (g_cfg) return;
    wxString file = paths::ConfigDir() + wxFileName::GetPathSeparator() + "turboide.ini";
    g_cfg = new wxFileConfig("turboIDE", wxEmptyString, file, wxEmptyString, wxCONFIG_USE_LOCAL_FILE);
    wxConfigBase::Set(g_cfg);  // dipakai juga oleh wxFileHistory & persistence
}

wxFileConfig& Get() {
    if (!g_cfg) Init();
    return *g_cfg;
}

wxString Str(const wxString& key, const wxString& def) { return Get().Read("/" + key, def); }
long Int(const wxString& key, long def) { return Get().ReadLong("/" + key, def); }
bool Bool(const wxString& key, bool def) { return Get().ReadBool("/" + key, def); }
void Set(const wxString& key, const wxString& value) { Get().Write("/" + key, value); }
void SetInt(const wxString& key, long value) { Get().Write("/" + key, value); }
void SetBool(const wxString& key, bool value) { Get().Write("/" + key, value); }
void Flush() { if (g_cfg) g_cfg->Flush(); }

}  // namespace config
