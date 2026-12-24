#pragma once
#include <wx/arrstr.h>
#include <wx/string.h>

class wxTopLevelWindow;
class wxWindow;

// Sedikit integrasi OS yang tidak disediakan wxWidgets secara langsung.
namespace platform {
bool MoveToTrash(const wxString& path, wxString* err);  // false → pemanggil boleh menawarkan hapus permanen
void RevealInFileManager(const wxString& path);
// Windows/Linux: ikon di judul jendela, taskbar, dan dialog About (macOS memakai ikon di bundle .app).
void SetWindowIcon(wxTopLevelWindow* w);
bool OpenTerminalWith(const wxString& command, const wxString& cwd, wxString* err);
wxString ShellQuote(const wxString& s);  // kutip aman untuk sh (POSIX)
// Render jendela milik sendiri ke PNG (uji visual/CI; tidak butuh izin screen recording).
bool SnapshotWindow(wxWindow* w, const wxString& pngPath);
// Dialog buka yang bisa memilih file DAN folder sekaligus (macOS NSOpenPanel).
// false = tidak didukung di OS ini → pakai wxFileDialog / wxDirDialog biasa.
bool ChooseFilesOrFolders(wxWindow* parent, const wxString& message, const wxString& startDir, wxArrayString* out);
// macOS: gambar semua subview ke SATU layer milik content view (bukan satu
// IOSurface per view) — memangkas puluhan MB buffer grafis. No-op di OS lain.
void FlattenWindowLayers(wxWindow* topLevel);
// Bawa aplikasi ke depan (dipakai proses askpass git yang dijalankan di latar).
void BringToFront();
// macOS 11+: wxCheckListBox memakai gaya tabel "automatic" yang memberi kolom
// centang ruang ±115 pt (teks jauh dari kotaknya). Rapatkan. No-op di OS lain.
void TightenCheckList(wxWindow* list);
}
