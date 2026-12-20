#pragma once
#include <wx/string.h>

class wxWindow;

// Sedikit integrasi OS yang tidak disediakan wxWidgets secara langsung.
namespace platform {
bool MoveToTrash(const wxString& path, wxString* err);  // false → pemanggil boleh menawarkan hapus permanen
void RevealInFileManager(const wxString& path);
bool OpenTerminalWith(const wxString& command, const wxString& cwd, wxString* err);
wxString ShellQuote(const wxString& s);  // kutip aman untuk sh (POSIX)
// Render jendela milik sendiri ke PNG (uji visual/CI; tidak butuh izin screen recording).
bool SnapshotWindow(wxWindow* w, const wxString& pngPath);
// macOS: gambar semua subview ke SATU layer milik content view (bukan satu
// IOSurface per view) — memangkas puluhan MB buffer grafis. No-op di OS lain.
void FlattenWindowLayers(wxWindow* topLevel);
}
