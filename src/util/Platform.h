#pragma once
#include <wx/arrstr.h>
#include <wx/string.h>

class wxBitmap;
class wxDC;
class wxTopLevelWindow;
class wxWindow;

// Sedikit integrasi OS yang tidak disediakan wxWidgets secara langsung.
namespace platform {
bool MoveToTrash(const wxString& path, wxString* err);  // false → pemanggil boleh menawarkan hapus permanen
void RevealInFileManager(const wxString& path);
// Windows/Linux: ikon di judul jendela, taskbar, dan dialog About (macOS memakai ikon di bundle .app).
void SetWindowIcon(wxTopLevelWindow* w);
wxString QuotePath(const wxString& path);  // seperti saat path diketik di shell; dikutip hanya bila perlu
// Render jendela milik sendiri ke PNG (uji visual/CI; tidak butuh izin screen recording).
bool SnapshotWindow(wxWindow* w, const wxString& pngPath);
// Dialog buka yang bisa memilih file DAN folder sekaligus (macOS NSOpenPanel).
// false = tidak didukung di OS ini → pakai wxFileDialog / wxDirDialog biasa.
bool ChooseFilesOrFolders(wxWindow* parent, const wxString& message, const wxString& startDir, wxArrayString* out);
// macOS: gambar semua subview ke SATU layer milik content view (bukan satu
// IOSurface per view) — memangkas puluhan MB buffer grafis. No-op di OS lain.
void FlattenWindowLayers(wxWindow* topLevel);
#ifdef __WXOSX__
// Pasang bitmap langsung sebagai isi jendela; wxEVT_PAINT tidak dipakai lagi. Untuk jendela yang terus berubah:
// jalur gambar biasa AppKit menahan 50-80 MB memori GPU selama isinya bergerak, cara ini tidak sama sekali.
void ShowBitmap(wxWindow* w, const wxBitmap& bmp);
#endif
#ifdef __WXMSW__
bool FontHas(const wxDC& dc, char32_t c);  // huruf c ada di font yang sedang dipakai dc
#endif
// Bawa aplikasi ke depan (dipakai proses askpass git yang dijalankan di latar).
void BringToFront();
// macOS 11+: wxCheckListBox memakai gaya tabel "automatic" yang memberi kolom
// centang ruang ±115 pt (teks jauh dari kotaknya). Rapatkan. No-op di OS lain.
void TightenCheckList(wxWindow* list);
}
