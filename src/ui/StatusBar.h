#pragma once
#include <wx/timer.h>
#include <wx/window.h>

#include <functional>

// Status bar digambar sendiri: posisi, encoding, EOL, indent, bahasa (bisa
// diklik untuk diganti), pesan, branch git (klik = pindah branch), dan RAM turboIDE.
class StatusBar : public wxWindow {
public:
    enum Field { Pos, Encoding, Eol, Indent, Lang, Message, Branch, Ram, FieldCount };
    enum Tone { ToneNormal, ToneOk, ToneError, ToneBusy };

    explicit StatusBar(wxWindow* parent);
    void SetText(Field f, const wxString& text);
    // Pesan ok/error hilang sendiri setelah 10 detik; ToneBusy bertahan sampai diganti.
    void SetMessage(const wxString& text, Tone tone = ToneNormal);
    void ClearTransient();  // hapus pesan kecuali yang sedang "busy"
    void ApplyTheme();

    std::function<void(Field, const wxPoint& screenPos)> onClick;

private:
    void Relayout();
    void OnPaint(wxPaintEvent&);
    void OnMouse(wxMouseEvent& e);
    bool Clickable(int f) const { return f == Encoding || f == Eol || f == Indent || f == Lang || f == Branch; }

    wxString m_text[FieldCount];
    wxRect m_rect[FieldCount];
    Tone m_tone = ToneNormal;
    wxTimer m_clear;
    int m_hover = -1;
};
