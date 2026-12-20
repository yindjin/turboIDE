#include "ui/TabBar.h"

#include "theme/Theme.h"

#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/control.h>

#include <algorithm>

TabBar::TabBar(wxWindow* parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetFont(theme::UiFont());
    SetMinSize(wxSize(-1, FromDIP(34)));
    Bind(wxEVT_PAINT, &TabBar::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Relayout(); Refresh(); e.Skip(); });
    for (auto t : {wxEVT_LEFT_DOWN, wxEVT_MIDDLE_DOWN, wxEVT_RIGHT_DOWN, wxEVT_MOTION, wxEVT_LEAVE_WINDOW,
                   wxEVT_MOUSEWHEEL, wxEVT_LEFT_DCLICK})
        Bind(t, &TabBar::OnMouse, this);
}

int TabBar::Add(const wxString& title, const wxString& tooltip) {
    m_tabs.push_back({title, tooltip});
    Relayout();
    Refresh();
    return Count() - 1;
}

void TabBar::Remove(int idx) {
    if (idx < 0 || idx >= Count()) return;
    m_tabs.erase(m_tabs.begin() + idx);
    if (m_active >= Count()) m_active = Count() - 1;
    else if (m_active > idx) --m_active;
    m_hover = -1;
    Relayout();
    Refresh();
}

void TabBar::Move(int from, int to) {
    if (from == to || from < 0 || to < 0 || from >= Count() || to >= Count()) return;
    Tab t = m_tabs[from];
    m_tabs.erase(m_tabs.begin() + from);
    m_tabs.insert(m_tabs.begin() + to, t);
    Relayout();
    Refresh();
}

void TabBar::SetActive(int idx) {
    m_active = idx;
    EnsureVisible(idx);
    Refresh();
}

void TabBar::SetTitle(int idx, const wxString& title, const wxString& tooltip) {
    if (idx < 0 || idx >= Count()) return;
    m_tabs[idx].title = title;
    m_tabs[idx].tooltip = tooltip;
    Relayout();
    Refresh();
}

void TabBar::SetModified(int idx, bool modified) {
    if (idx < 0 || idx >= Count() || m_tabs[idx].modified == modified) return;
    m_tabs[idx].modified = modified;
    Refresh();
}

void TabBar::ApplyTheme() {
    SetBackgroundColour(theme::Current().panel);
    Refresh();
}

void TabBar::Relayout() {
    wxClientDC dc(this);
    dc.SetFont(GetFont());
    const int h = GetClientSize().y, pad = FromDIP(12), closeSz = FromDIP(16), gap = FromDIP(6);
    int x = 0;
    for (Tab& t : m_tabs) {
        int w = dc.GetTextExtent(t.title).x + pad * 2 + closeSz + gap;
        w = std::max(FromDIP(90), std::min(w, FromDIP(240)));
        t.rect = wxRect(x, 0, w, h);
        t.close = wxRect(x + w - pad - closeSz + FromDIP(4), (h - closeSz) / 2, closeSz, closeSz);
        x += w;
    }
    m_total = x;
    m_scroll = std::max(0, std::min(m_scroll, m_total - GetClientSize().x));
}

void TabBar::EnsureVisible(int idx) {
    if (idx < 0 || idx >= Count()) return;
    const wxRect& r = m_tabs[idx].rect;
    int w = GetClientSize().x;
    if (r.x < m_scroll) m_scroll = r.x;
    else if (r.GetRight() > m_scroll + w) m_scroll = r.GetRight() - w + 1;
    m_scroll = std::max(0, std::min(m_scroll, std::max(0, m_total - w)));
}

int TabBar::HitTab(const wxPoint& p) const {
    for (int i = 0; i < Count(); ++i) {
        wxRect r = m_tabs[i].rect;
        r.x -= m_scroll;
        if (r.Contains(p)) return i;
    }
    return -1;
}

bool TabBar::HitClose(int idx, const wxPoint& p) const {
    if (idx < 0) return false;
    wxRect r = m_tabs[idx].close;
    r.x -= m_scroll;
    return r.Inflate(FromDIP(2)).Contains(p);
}

void TabBar::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    const Theme& th = theme::Current();
    const wxSize sz = GetClientSize();
    dc.SetBackground(wxBrush(th.panel));
    dc.Clear();
    dc.SetFont(GetFont());
    dc.SetPen(wxPen(th.border));
    dc.DrawLine(0, sz.y - 1, sz.x, sz.y - 1);
    const int pad = FromDIP(12);
    for (int i = 0; i < Count(); ++i) {
        const Tab& t = m_tabs[i];
        wxRect r = t.rect;
        r.x -= m_scroll;
        if (r.GetRight() < 0 || r.x > sz.x) continue;
        const bool active = i == m_active, hover = i == m_hover;
        if (active || hover) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(active ? th.bg : th.hover));
            dc.DrawRectangle(r.x, 0, r.width, active ? sz.y : sz.y - 1);
        }
        if (active) {
            dc.SetBrush(wxBrush(th.accent));
            dc.DrawRectangle(r.x, 0, r.width, FromDIP(2));
        }
        dc.SetPen(wxPen(th.border));
        dc.DrawLine(r.GetRight(), FromDIP(8), r.GetRight(), sz.y - FromDIP(8));
        dc.SetTextForeground(active ? th.text : th.subtext);
        wxRect textRect(r.x + pad, 0, r.width - pad * 2 - FromDIP(16), sz.y);
        wxString label = wxControl::Ellipsize(t.title, dc, wxELLIPSIZE_MIDDLE, textRect.width);
        dc.DrawLabel(label, textRect, wxALIGN_LEFT | wxALIGN_CENTER_VERTICAL);
        wxRect c = t.close;
        c.x -= m_scroll;
        const bool showX = hover || active;
        if (t.modified && !(hover && m_hoverClose)) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(active ? th.accent : th.subtext));
            dc.DrawCircle(c.x + c.width / 2, c.y + c.height / 2, FromDIP(4));
        } else if (showX) {
            if (hover && m_hoverClose) {
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(wxBrush(th.selection));
                dc.DrawRoundedRectangle(c, FromDIP(3));
            }
            dc.SetPen(wxPen(active ? th.text : th.subtext, FromDIP(1) + 1));
            const int m = FromDIP(5);
            dc.DrawLine(c.x + m, c.y + m, c.GetRight() - m + 1, c.GetBottom() - m + 1);
            dc.DrawLine(c.GetRight() - m + 1, c.y + m, c.x + m, c.GetBottom() - m + 1);
        }
    }
}

void TabBar::OnMouse(wxMouseEvent& e) {
    const wxPoint p = e.GetPosition();
    const int hit = HitTab(p);
    const wxEventType t = e.GetEventType();
    if (t == wxEVT_MOTION || t == wxEVT_LEAVE_WINDOW) {
        int hover = t == wxEVT_LEAVE_WINDOW ? -1 : hit;
        bool hc = hover >= 0 && HitClose(hover, p);
        if (hover != m_hover || hc != m_hoverClose) {
            m_hover = hover;
            m_hoverClose = hc;
            SetToolTip(hover >= 0 ? m_tabs[hover].tooltip : wxString());
            Refresh();
        }
    } else if (t == wxEVT_MOUSEWHEEL) {
        int delta = e.GetWheelRotation() > 0 ? -FromDIP(60) : FromDIP(60);
        m_scroll = std::max(0, std::min(m_scroll + delta, std::max(0, m_total - GetClientSize().x)));
        Refresh();
    } else if (t == wxEVT_LEFT_DOWN) {
        if (hit >= 0 && HitClose(hit, p)) {
            if (onClose) onClose(hit);
        } else if (hit >= 0) {
            if (onSelect) onSelect(hit);
        }
    } else if (t == wxEVT_MIDDLE_DOWN) {
        if (hit >= 0 && onClose) onClose(hit);
    } else if (t == wxEVT_RIGHT_DOWN) {
        if (hit >= 0 && onContext) onContext(hit, p);
    } else if (t == wxEVT_LEFT_DCLICK) {
        if (hit < 0 && onNew) onNew();
    }
}
