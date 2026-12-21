#include "ui/StatusBar.h"

#include "theme/Theme.h"

#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/control.h>
#include <algorithm>

StatusBar::StatusBar(wxWindow* parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetFont(theme::UiFont(-1));
    SetMinSize(wxSize(-1, FromDIP(24)));
    Bind(wxEVT_PAINT, &StatusBar::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Relayout(); Refresh(); e.Skip(); });
    for (auto t : {wxEVT_LEFT_DOWN, wxEVT_MOTION, wxEVT_LEAVE_WINDOW}) Bind(t, &StatusBar::OnMouse, this);
    m_clear.SetOwner(this);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { ClearTransient(); });
}

void StatusBar::SetText(Field f, const wxString& text) {
    if (m_text[f] == text) return;
    m_text[f] = text;
    Relayout();
    Refresh();
}

void StatusBar::SetMessage(const wxString& text, Tone tone) {
    m_tone = tone;
    m_text[Message] = text;
    if (!text.empty() && tone != ToneBusy) m_clear.StartOnce(10000);
    else m_clear.Stop();
    Relayout();
    Refresh();
}

void StatusBar::ClearTransient() {
    if (m_tone == ToneBusy || m_text[Message].empty()) return;
    SetMessage(wxEmptyString);
}

void StatusBar::ApplyTheme() {
    SetBackgroundColour(theme::Current().chrome);
    Refresh();
}

void StatusBar::Relayout() {
    wxClientDC dc(this);
    dc.SetFont(GetFont());
    const int h = GetClientSize().y, pad = FromDIP(9);
    int x = FromDIP(4);
    for (int f : {Pos, Encoding, Eol, Indent, Lang}) {
        if (m_text[f].empty()) { m_rect[f] = wxRect(); continue; }
        int w = dc.GetTextExtent(m_text[f]).x + pad * 2;
        m_rect[f] = wxRect(x, 0, w, h);
        x += w;
    }
    int ramW = m_text[Ram].empty() ? 0 : dc.GetTextExtent(m_text[Ram]).x + pad * 2;
    m_rect[Ram] = wxRect(GetClientSize().x - ramW - FromDIP(4), 0, ramW, h);
    const int brW = m_text[Branch].empty() ? 0 : dc.GetTextExtent(m_text[Branch]).x + pad * 2;
    m_rect[Branch] = brW ? wxRect(m_rect[Ram].x - brW, 0, brW, h) : wxRect();
    const int right = brW ? m_rect[Branch].x : m_rect[Ram].x;
    m_rect[Message] = wxRect(x + pad, 0, std::max(0, right - x - pad * 2), h);
}

void StatusBar::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    const Theme& t = theme::Current();
    dc.SetBackground(wxBrush(t.chrome));
    dc.Clear();
    dc.SetFont(GetFont());
    for (int f = 0; f < FieldCount; ++f) {
        if (m_text[f].empty() || m_rect[f].IsEmpty()) continue;
        if (f == m_hover && Clickable(f)) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(t.hover));
            dc.DrawRectangle(m_rect[f]);
        }
        wxColour c = t.subtext;
        if (f == Message) c = m_tone == ToneOk ? t.success : m_tone == ToneError ? t.error : m_tone == ToneBusy ? t.accent : t.subtext;
        if (f == Lang) c = t.text;
        dc.SetTextForeground(c);
        wxString text = f == Message ? wxControl::Ellipsize(m_text[f], dc, wxELLIPSIZE_END, m_rect[f].width) : m_text[f];
        dc.DrawLabel(text, m_rect[f], (f == Message ? wxALIGN_LEFT : wxALIGN_CENTER_HORIZONTAL) | wxALIGN_CENTER_VERTICAL);
    }
}

void StatusBar::OnMouse(wxMouseEvent& e) {
    int hit = -1;
    for (int f = 0; f < FieldCount; ++f)
        if (Clickable(f) && m_rect[f].Contains(e.GetPosition())) hit = f;
    if (e.GetEventType() == wxEVT_LEFT_DOWN) {
        if (hit >= 0 && onClick) onClick(static_cast<Field>(hit), ClientToScreen(wxPoint(m_rect[hit].x, 0)));
        return;
    }
    if (e.GetEventType() == wxEVT_LEAVE_WINDOW) hit = -1;
    if (hit != m_hover) {
        m_hover = hit;
        SetCursor(hit >= 0 ? wxCursor(wxCURSOR_HAND) : wxNullCursor);
        Refresh();
    }
}
