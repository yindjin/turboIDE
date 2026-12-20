#include "util/Paths.h"

#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

namespace {
wxString Ensure(const wxString& dir) {
    if (!wxDirExists(dir)) wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    return dir;
}
}

namespace paths {

wxString Home() { return wxGetHomeDir(); }

wxString ConfigDir() {
    static wxString dir;
    if (dir.empty() && wxGetEnv("TURBOIDE_CONFIG_DIR", &dir) && !dir.empty()) Ensure(dir);  // untuk uji/CI
    if (dir.empty()) {
#if defined(__WXMSW__) || defined(__WXOSX__)
        dir = wxStandardPaths::Get().GetUserDataDir();  // %APPDATA%\turboIDE, ~/Library/Application Support/turboIDE
#else
        wxString xdg;
        if (!wxGetEnv("XDG_CONFIG_HOME", &xdg) || xdg.empty()) xdg = Home() + "/.config";
        dir = xdg + "/turboIDE";
#endif
        Ensure(dir);
    }
    return dir;
}

wxString CacheDir() {
    static wxString dir;
    if (dir.empty()) {
#if defined(__WXMSW__)
        dir = wxStandardPaths::Get().GetUserLocalDataDir() + "\\cache";
#elif defined(__WXOSX__)
        dir = Home() + "/Library/Caches/turboIDE";
#else
        wxString xdg;
        if (!wxGetEnv("XDG_CACHE_HOME", &xdg) || xdg.empty()) xdg = Home() + "/.cache";
        dir = xdg + "/turboIDE";
#endif
        Ensure(dir);
    }
    return dir;
}

wxString CacheSubdir(const wxString& name) {
    return Ensure(CacheDir() + wxFileName::GetPathSeparator() + name);
}

}  // namespace paths
