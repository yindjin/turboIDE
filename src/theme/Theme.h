#pragma once
#include "lang/Languages.h"

#include <wx/colour.h>
#include <wx/font.h>

#include <cstdint>

class wxStyledTextCtrl;
class wxWindow;

// Dua tema saja: Dark (Catppuccin Mocha) dan White (aksen Catppuccin Latte di
// atas putih). Semua komponen membaca warna dari sini.
struct Theme {
    bool dark;
    // UI
    wxColour bg, panel, chrome, text, subtext, muted, lineHi, selection, caret, lineNo, lineNoActive;
    wxColour border, hover, accent, success, warning, error, codeBg, guide;
    // Sintaks
    wxColour comment, keyword, type, string, number, op, function, annotation, tag, attribute, variable,
        property, constant, escape, regex;
    // 16 warna ANSI untuk terminal (0xRRGGBB)
    uint32_t ansi[16];

    wxColour For(Tok t) const;
};

namespace theme {

const Theme& Current();
bool IsDark();
void SetDark(bool dark);

wxFont EditorFont();
void SetEditorFont(const wxFont& font);
wxFont UiFont(int deltaPt = 0);

// Pengaturan tampilan level-view (caret, seleksi, margin, marker) + style lexer.
void ApplyEditor(wxStyledTextCtrl* stc, LangId lang, bool withMargins);
// Style untuk kontrol Scintilla non-editor (output, chat): hanya warna dasar.
void ApplyPlainScintilla(wxStyledTextCtrl* stc, const wxFont& font, const wxColour& bg);
void ApplyWindowColours(wxWindow* w, const wxColour& bg, const wxColour& fg);

constexpr int kMarkError = 1;
constexpr int kMarginNumbers = 0;
constexpr int kMarginMarkers = 1;
constexpr int kMarginFold = 2;

}  // namespace theme
