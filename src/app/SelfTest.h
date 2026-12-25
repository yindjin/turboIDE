#pragma once
#include <wx/string.h>

class TermView;
class wxWindow;

// Bagian dari --selftest-editor (dijalankan CI di Windows, macOS, dan Linux): menguji komponen asli
// di jendela tersembunyi `host`. Hasil = jumlah uji yang gagal.
int RunComponentSelfTest(wxWindow* host);

// Untuk --selftest-ai: ketikkan tiap baris `script` seperti pengguna, tunggu keluarannya tenang. false = sesi mati.
bool TypeIntoTerminal(TermView* term, const wxString& script);
