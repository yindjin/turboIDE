#pragma once
#include "editor/Document.h"

#include <wx/stc/stc.h>

#include <functional>
#include <string>

// SATU wxStyledTextCtrl untuk semua tab. Tiap Document hanya memegang pointer
// dokumen Scintilla; ShowDoc() menukar dokumen + memulihkan posisi kursor/scroll.
class EditorView : public wxStyledTextCtrl {
public:
    explicit EditorView(wxWindow* parent);
    ~EditorView() override;

    void* NewSciDoc();
    void FreeSciDoc(Document* d);

    void ShowDoc(Document* d);
    Document* Doc() const { return m_doc; }

    static constexpr const char* kBinaryError = "__binary__";
    // Baca dari disk ke d (d jadi dokumen aktif). File biner ditolak kecuali allowBinary.
    bool Load(Document* d, wxString* err, bool allowBinary = false);
    bool Save(Document* d, const wxString& path, wxString* err);
    void SetLanguage(Document* d, LangId lang);
    void SetIndentStyle(Document* d, bool useTabs, int width, bool convert);
    void SetEolMode(Document* d, int eol);

    void ApplyTheme();
    bool ToggleComment();  // false = bahasa tanpa komentar (JSON, log)
    void Reindent();
    void GoToLine(int line, int col = 0);
    void MarkError(int line);
    void ClearErrorMarks();

    std::string RawText(int start, int end);
    // Ganti semua kemunculan (teks biasa, bukan regex) dalam satu langkah undo.
    // sciFlags = wxSTC_FIND_MATCHCASE / wxSTC_FIND_WHOLEWORD. Hasil = jumlah penggantian.
    int ReplaceAll(const wxString& what, const wxString& with, int sciFlags);
    std::string LineRaw(int line);  // tanpa EOL
    wxString EolString() const;

    LangId sqlFallback = LangId::MySQL;  // dialek untuk .sql yang ambigu (preferensi proyek)

    std::function<void()> onUiUpdate;
    std::function<void(Document*)> onModifiedChanged;

private:
    void SaveViewState();
    void RestoreViewState();
    void ApplyLexer(Document* d);
    void ApplyDocSettings(Document* d);
    void UpdateLineNumberWidth(bool force);
    void ToggleLineComment(int l1, int l2, const wxString& token);
    int ReplaceChanged(const std::string& text);
    void ToggleBlockComment(int l1, int l2, const wxString& open, const wxString& close);

    void OnCharAdded(wxStyledTextEvent& e);
    void OnStyleNeeded(wxStyledTextEvent& e);
    void OnUpdateUI(wxStyledTextEvent& e);
    void OnModified(wxStyledTextEvent& e);

    Document* m_doc = nullptr;
    void* m_blank = nullptr;
    int m_lineDigits = 0;
};
