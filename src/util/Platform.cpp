#include "util/Platform.h"

#include "util/Argv.h"
#include "util/ShellEnv.h"

#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/filename.h>
#include <wx/image.h>
#include <wx/stdpaths.h>
#include <wx/toplevel.h>
#include <wx/window.h>
#include <wx/utils.h>

#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>  // windows.h tanpa makro yang bentrok dengan wx
#include <shellapi.h>
#endif

namespace {

#ifndef __WXOSX__
void NeedPng() {
    if (!wxImage::FindHandler(wxBITMAP_TYPE_PNG)) wxImage::AddHandler(new wxPNGHandler);
}
#endif

#if !defined(__WXMSW__) && !defined(__WXOSX__)
wxString FindInPath(const wxString& exe) {
    for (const wxString& d : shellenv::PathDirs()) {
        wxString p = d + "/" + exe;
        if (wxFileName::IsFileExecutable(p)) return p;
    }
    return {};
}
#endif

}  // namespace

namespace platform {

wxString QuotePath(const wxString& path) {
#ifdef __WXMSW__
    return path.find_first_of(" &()^;,=") == wxString::npos ? path : "\"" + path + "\"";
#else
    bool plain = !path.empty();
    for (wxUniChar c : path) plain = plain && (c >= 128 || wxIsalnum(c) || wxString("/._-+@%:,=").Find(c) != wxNOT_FOUND);
    if (plain) return path;
    wxString q = path;
    q.Replace("'", "'\\''");
    return "'" + q + "'";
#endif
}

#ifdef __WXMSW__
bool FontHas(const wxDC& dc, char32_t c) {
    WORD glyph = 0;
    const wchar_t w = static_cast<wchar_t>(c);
    return c <= 0xFFFF && GetGlyphIndicesW(static_cast<HDC>(dc.GetHDC()), &w, 1, &glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1 &&
           glyph != 0xFFFF;
}
#endif

#ifndef __WXOSX__  // versi macOS ada di Platform_mac.mm

bool MoveToTrash(const wxString& path, wxString* err) {
#ifdef __WXMSW__
    std::wstring from = path.ToStdWstring();
    from.push_back(L'\0');  // SHFileOperation butuh double-NUL
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    int r = SHFileOperationW(&op);
    if (r == 0 && !op.fAnyOperationsAborted) return true;
    if (err) *err = wxString::Format("SHFileOperation gagal (%d)", r);
    return false;
#else
    wxString gio = FindInPath("gio");
    if (gio.empty()) {
        if (err) *err = "perintah 'gio' tidak ditemukan";
        return false;
    }
    wxArrayString args;
    for (const wxString& a : {gio, wxString("trash"), wxString("--"), path}) args.Add(a);
    long rc = ExecArgv(args, wxEXEC_SYNC | wxEXEC_NODISABLE);
    if (rc == 0) return true;
    if (err) *err = wxString::Format("gio trash gagal (%ld)", rc);
    return false;
#endif
}

void RevealInFileManager(const wxString& path) {
#ifdef __WXMSW__
    wxExecute("explorer.exe /select,\"" + path + "\"", wxEXEC_ASYNC);
#else
    wxString dir = wxDirExists(path) ? path : wxFileName(path).GetPath();
    wxLaunchDefaultApplication(dir);
#endif
}

void SetWindowIcon(wxTopLevelWindow* w) {
#ifdef __WXMSW__
    w->SetIcons(wxIconBundle("turboide", nullptr));  // turboide.rc
#else
    // Untuk X11: di Wayland, desktop mengambil ikonnya sendiri lewat turboide.desktop.
    const wxString png = wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath() +
                         "/../share/icons/hicolor/64x64/apps/turboide.png";
    if (!wxFileExists(png)) return;  // dijalankan dari folder build
    NeedPng();
    wxIcon icon;
    icon.CopyFromBitmap(wxBitmap(wxImage(png, wxBITMAP_TYPE_PNG)));
    w->SetIcon(icon);
#endif
}

bool SnapshotWindow(wxWindow* w, const wxString& pngPath) {
    wxClientDC src(w);
    wxSize sz = w->GetClientSize();
    wxBitmap bmp(sz);
    wxMemoryDC mem(bmp);
    mem.Blit(0, 0, sz.x, sz.y, &src, 0, 0);
    mem.SelectObject(wxNullBitmap);
    NeedPng();
    return bmp.SaveFile(pngPath, wxBITMAP_TYPE_PNG);
}

void FlattenWindowLayers(wxWindow*) {}

void BringToFront() {}  // Windows/Linux: dialog modal baru sudah tampil di depan

void TightenCheckList(wxWindow*) {}

bool ChooseFilesOrFolders(wxWindow*, const wxString&, const wxString&, wxArrayString*) { return false; }

#endif  // !__WXOSX__

}  // namespace platform
