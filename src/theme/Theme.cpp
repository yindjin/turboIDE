#include "theme/Theme.h"

#include "util/Config.h"

#include <wx/fontenum.h>
#include <wx/settings.h>
#include <wx/stc/stc.h>

#include <algorithm>

namespace {

Theme MakeDark() {
    Theme t{};
    t.dark = true;
    t.bg = wxColour("#1e1e2e");       // Base
    t.panel = wxColour("#181825");    // Mantle
    t.chrome = wxColour("#11111b");   // Crust
    t.text = wxColour("#cdd6f4");
    t.subtext = wxColour("#a6adc8");
    t.muted = wxColour("#6c7086");
    t.lineHi = wxColour("#313244");
    t.selection = wxColour("#45475a");
    t.caret = wxColour("#f5e0dc");
    t.lineNo = wxColour("#6c7086");
    t.lineNoActive = wxColour("#b4befe");
    t.border = wxColour("#313244");
    t.hover = wxColour("#313244");
    t.accent = wxColour("#cba6f7");
    t.success = wxColour("#a6e3a1");
    t.warning = wxColour("#f9e2af");
    t.error = wxColour("#f38ba8");
    t.codeBg = wxColour("#181825");
    t.guide = wxColour("#45475a");
    t.comment = wxColour("#9399b2");
    t.keyword = wxColour("#cba6f7");
    t.type = wxColour("#f9e2af");
    t.string = wxColour("#a6e3a1");
    t.number = wxColour("#fab387");
    t.op = wxColour("#89dceb");
    t.function = wxColour("#89b4fa");
    t.annotation = wxColour("#f5c2e7");
    t.tag = wxColour("#89b4fa");
    t.attribute = wxColour("#f9e2af");
    t.variable = wxColour("#eba0ac");
    t.property = wxColour("#89b4fa");
    t.constant = wxColour("#fab387");
    t.escape = wxColour("#f5c2e7");
    t.regex = wxColour("#f5c2e7");
    const uint32_t ansi[16] = {0x45475a, 0xf38ba8, 0xa6e3a1, 0xf9e2af, 0x89b4fa, 0xf5c2e7, 0x94e2d5, 0xbac2de,
                               0x585b70, 0xf38ba8, 0xa6e3a1, 0xf9e2af, 0x89b4fa, 0xf5c2e7, 0x94e2d5, 0xa6adc8};
    std::copy(ansi, ansi + 16, t.ansi);
    return t;
}

Theme MakeWhite() {
    Theme t{};
    t.dark = false;
    t.bg = wxColour("#ffffff");
    t.panel = wxColour("#e6e9ef");    // Latte Mantle
    t.chrome = wxColour("#dce0e8");   // Latte Crust
    t.text = wxColour("#4c4f69");
    t.subtext = wxColour("#6c6f85");
    t.muted = wxColour("#9ca0b0");
    t.lineHi = wxColour("#eff1f5");
    t.selection = wxColour("#ccd0da");
    t.caret = wxColour("#dc8a78");
    t.lineNo = wxColour("#9ca0b0");
    t.lineNoActive = wxColour("#7287fd");
    t.border = wxColour("#ccd0da");
    t.hover = wxColour("#dce0e8");
    t.accent = wxColour("#8839ef");
    t.success = wxColour("#40a02b");
    t.warning = wxColour("#df8e1d");
    t.error = wxColour("#d20f39");
    t.codeBg = wxColour("#eff1f5");
    t.guide = wxColour("#dce0e8");
    t.comment = wxColour("#7c7f93");
    t.keyword = wxColour("#8839ef");
    t.type = wxColour("#df8e1d");
    t.string = wxColour("#40a02b");
    t.number = wxColour("#fe640b");
    t.op = wxColour("#04a5e5");
    t.function = wxColour("#1e66f5");
    t.annotation = wxColour("#ea76cb");
    t.tag = wxColour("#1e66f5");
    t.attribute = wxColour("#df8e1d");
    t.variable = wxColour("#e64553");
    t.property = wxColour("#1e66f5");
    t.constant = wxColour("#fe640b");
    t.escape = wxColour("#ea76cb");
    t.regex = wxColour("#ea76cb");
    const uint32_t ansi[16] = {0x5c5f77, 0xd20f39, 0x40a02b, 0xdf8e1d, 0x1e66f5, 0xea76cb, 0x179299, 0xacb0be,
                               0x6c6f85, 0xd20f39, 0x40a02b, 0xdf8e1d, 0x1e66f5, 0xea76cb, 0x179299, 0xbcc0cc};
    std::copy(ansi, ansi + 16, t.ansi);
    return t;
}

// Dibuat saat pertama dipakai (bukan saat static init, sebelum wx siap).
const Theme& DarkTheme() {
    static const Theme t = MakeDark();
    return t;
}
const Theme& WhiteTheme() {
    static const Theme t = MakeWhite();
    return t;
}
bool g_dark = true;
wxFont g_editorFont;

wxFont DefaultEditorFont() {
#if defined(__WXOSX__)
    const char* faces[] = {"Menlo", "Monaco"};
    int size = 13;
#elif defined(__WXMSW__)
    const char* faces[] = {"Cascadia Mono", "Consolas"};
    int size = 10;
#else
    const char* faces[] = {"DejaVu Sans Mono", "Monospace"};
    int size = 11;
#endif
    for (const char* f : faces)
        if (wxFontEnumerator::IsValidFacename(f))
            return wxFont(wxFontInfo(size).FaceName(f));
    return wxFont(wxFontInfo(size).Family(wxFONTFAMILY_TELETYPE));
}

}  // namespace

wxColour Theme::For(Tok t) const {
    switch (t) {
        case Tok::Comment: return comment;
        case Tok::Keyword: return keyword;
        case Tok::Type: return type;
        case Tok::String: return string;
        case Tok::Number: return number;
        case Tok::Operator: return op;
        case Tok::Function: return function;
        case Tok::Annotation: return annotation;
        case Tok::Tag: return tag;
        case Tok::Attribute: return attribute;
        case Tok::Variable: return variable;
        case Tok::Property: return property;
        case Tok::Constant: return constant;
        case Tok::Error: return error;
        case Tok::Escape: return escape;
        case Tok::Regex: return regex;
        case Tok::Dim: return comment;
        case Tok::Default: break;
    }
    return text;
}

namespace theme {

const Theme& Current() { return g_dark ? DarkTheme() : WhiteTheme(); }
bool IsDark() { return g_dark; }
void SetDark(bool dark) { g_dark = dark; }

wxFont EditorFont() {
    if (!g_editorFont.IsOk()) {
        wxString face = config::Str("editor/font_face");
        long size = config::Int("editor/font_size", 0);
        wxFont def = DefaultEditorFont();
        if (!face.empty() && wxFontEnumerator::IsValidFacename(face)) def.SetFaceName(face);
        if (size >= 6 && size <= 72) def.SetPointSize(static_cast<int>(size));
        g_editorFont = def;
    }
    return g_editorFont;
}

void SetEditorFont(const wxFont& font) {
    g_editorFont = font;
    config::Set("editor/font_face", font.GetFaceName());
    config::SetInt("editor/font_size", font.GetPointSize());
}

wxFont UiFont(int deltaPt) {
    wxFont f = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    if (deltaPt) f.SetPointSize(f.GetPointSize() + deltaPt);
    return f;
}

void ApplyPlainScintilla(wxStyledTextCtrl* stc, const wxFont& font, const wxColour& bg) {
    const Theme& t = Current();
    stc->StyleResetDefault();
    stc->StyleSetFont(wxSTC_STYLE_DEFAULT, font);
    stc->StyleSetBackground(wxSTC_STYLE_DEFAULT, bg);
    stc->StyleSetForeground(wxSTC_STYLE_DEFAULT, t.text);
    stc->StyleClearAll();
    stc->SetCaretForeground(t.caret);
    stc->SetSelBackground(true, t.selection);
    stc->SetSelForeground(false, t.text);
    stc->SetCaretLineVisible(false);
    stc->SetHotspotActiveForeground(true, t.accent);
    stc->SetHotspotActiveUnderline(true);
    for (int m = 0; m < 5; ++m) stc->SetMarginWidth(m, 0);
    stc->SetMarginLeft(stc->FromDIP(6));
    stc->SetMarginRight(stc->FromDIP(6));
    stc->SetUseHorizontalScrollBar(false);
    stc->SetWrapMode(wxSTC_WRAP_WORD);
}

void ApplyEditor(wxStyledTextCtrl* stc, LangId lang, bool withMargins) {
    const Theme& t = Current();
    const LangDef& L = GetLang(lang);
    stc->StyleResetDefault();
    stc->StyleSetFont(wxSTC_STYLE_DEFAULT, EditorFont());
    stc->StyleSetBackground(wxSTC_STYLE_DEFAULT, t.bg);
    stc->StyleSetForeground(wxSTC_STYLE_DEFAULT, t.text);
    stc->StyleClearAll();
    for (const StyleMap& m : L.styles) {
        stc->StyleSetForeground(m.style, t.For(m.tok));
        if (m.tok == Tok::Comment || (m.attr & kItalic)) stc->StyleSetItalic(m.style, true);
        if (m.attr & kBold) stc->StyleSetBold(m.style, true);
        if (m.attr & kBlock) {
            stc->StyleSetBackground(m.style, t.codeBg);
            stc->StyleSetEOLFilled(m.style, true);
        }
    }
    // Style bawaan Scintilla direset oleh StyleClearAll, jadi diset ulang.
    stc->StyleSetBackground(wxSTC_STYLE_LINENUMBER, t.bg);
    stc->StyleSetForeground(wxSTC_STYLE_LINENUMBER, t.lineNo);
    stc->StyleSetBackground(wxSTC_STYLE_BRACELIGHT, t.selection);
    stc->StyleSetForeground(wxSTC_STYLE_BRACELIGHT, t.accent);
    stc->StyleSetBold(wxSTC_STYLE_BRACELIGHT, true);
    stc->StyleSetForeground(wxSTC_STYLE_BRACEBAD, t.error);
    stc->StyleSetBold(wxSTC_STYLE_BRACEBAD, true);
    stc->StyleSetForeground(wxSTC_STYLE_INDENTGUIDE, t.guide);
    stc->StyleSetBackground(wxSTC_STYLE_INDENTGUIDE, t.bg);
    stc->StyleSetForeground(wxSTC_STYLE_CONTROLCHAR, t.muted);

    stc->SetCaretForeground(t.caret);
    stc->SetCaretWidth(stc->FromDIP(2));
    stc->SetCaretLineVisible(true);
    stc->SetCaretLineBackground(t.lineHi);
    stc->SetSelBackground(true, t.selection);
    stc->SetSelForeground(false, t.text);
    stc->SetWhitespaceForeground(true, t.muted);
    stc->SetFoldMarginColour(true, t.bg);
    stc->SetFoldMarginHiColour(true, t.bg);

    if (withMargins) {
        stc->SetMarginType(kMarginNumbers, wxSTC_MARGIN_NUMBER);
        stc->SetMarginType(kMarginMarkers, wxSTC_MARGIN_SYMBOL);
        stc->SetMarginMask(kMarginMarkers, 1 << kMarkError);
        stc->SetMarginWidth(kMarginMarkers, stc->FromDIP(10));
        stc->SetMarginType(kMarginFold, wxSTC_MARGIN_SYMBOL);
        stc->SetMarginMask(kMarginFold, wxSTC_MASK_FOLDERS);
        stc->SetMarginSensitive(kMarginFold, true);
        const bool folds = L.lexer != wxSTC_LEX_NULL && L.lexer != wxSTC_LEX_CONTAINER;
        stc->SetMarginWidth(kMarginFold, folds ? stc->FromDIP(14) : 0);
        stc->SetMarginLeft(stc->FromDIP(4));
        const wxColour fg = t.lineNo, bg = t.bg;
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDEROPEN, wxSTC_MARK_ARROWDOWN, fg, fg);
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDER, wxSTC_MARK_ARROW, fg, fg);
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDEROPENMID, wxSTC_MARK_ARROWDOWN, fg, fg);
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDEREND, wxSTC_MARK_ARROW, fg, fg);
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDERSUB, wxSTC_MARK_EMPTY, fg, bg);
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDERTAIL, wxSTC_MARK_EMPTY, fg, bg);
        stc->MarkerDefine(wxSTC_MARKNUM_FOLDERMIDTAIL, wxSTC_MARK_EMPTY, fg, bg);
        stc->MarkerDefine(kMarkError, wxSTC_MARK_CIRCLE, t.error, t.error);
    }
}

void ApplyWindowColours(wxWindow* w, const wxColour& bg, const wxColour& fg) {
    w->SetBackgroundColour(bg);
    w->SetForegroundColour(fg);
    w->Refresh();
}

}  // namespace theme
