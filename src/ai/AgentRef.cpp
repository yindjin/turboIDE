#include "ai/AgentRef.h"

#include <wx/filename.h>

wxString AgentReference(AiProvider p, const wxString& path, const wxString& workDir, int first, int last) {
    wxFileName fn(path);
    wxString s = path;
    if (fn.MakeRelativeTo(workDir) && (fn.GetDirCount() == 0 || fn.GetDirs()[0] != "..")) s = fn.GetFullPath();
#ifdef __WXMSW__
    s.Replace("\\", "/");
#endif
    const wxString lines = first <= 0 ? wxString() : first == last ? wxString::Format("%d", first)
                                                                   : wxString::Format("%d-%d", first, last);
    switch (p) {
        case AiProvider::Claude:  // @a.txt#L2-3, @"nama berspasi.txt#L2-3"
            if (!lines.empty()) s += "#L" + lines;
            return s.Contains(" ") ? "@\"" + s + "\"" : "@" + s;
        case AiProvider::Gemini:  // hanya mengenal seluruh file; barisnya disebutkan
            s.Replace(" ", "\\ ");
            return "@" + s + (lines.empty() ? wxString() : " (baris " + lines + ")");
        case AiProvider::OpenAI:
            return s + (lines.empty() ? wxString() : ":" + lines);
    }
    return s;
}
