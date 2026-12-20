#pragma once
#include <wx/control.h>

// Label wxStaticText/tombol menafsirkan '&' sebagai mnemonic (karakternya
// hilang). Untuk teks bebas — kalimat, path, nama file — loloskan '&'.
inline wxString NoMnemonic(const wxString& text) { return wxControl::EscapeMnemonics(text); }
