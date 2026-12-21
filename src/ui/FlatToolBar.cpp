#include "ui/FlatToolBar.h"

#include "theme/Theme.h"

#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <algorithm>

FlatToolBar::FlatToolBar(wxWindow* parent, bool bottomBorder)
    : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_border(bottomBorder) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetFont(theme::UiFont());
    SetMinSize(wxSize(-1, FromDIP(38)));
    Bind(wxEVT_PAINT, &FlatToolBar::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Relayout(); Refresh(); e.Skip(); });
    for (auto t : {wxEVT_LEFT_DOWN, wxEVT_LEFT_UP, wxEVT_MOTION, wxEVT_LEAVE_WINDOW}) Bind(t, &FlatToolBar::OnMouse, this);
}

void FlatToolBar::AddTool(int id, Icon icon, const wxString& label, const wxString& tip, Role role) {
    Item it;
    it.id = id;
    it.icon = icon;
    it.label = label;
    it.tip = tip;
    it.role = role;
    m_items.push_back(it);
    ApplyTheme();
}

void FlatToolBar::AddSeparator() {
    Item it;
    it.sep = true;
    m_items.push_back(it);
}

void FlatToolBar::AddStretch() {
    Item it;
    it.stretch = true;
    m_items.push_back(it);
}

void FlatToolBar::EnableTool(int id, bool enable) {
    for (Item& it : m_items)
        if (it.id == id && it.enabled != enable) {
            it.enabled = enable;
            Refresh();
        }
}

wxRect FlatToolBar::ToolRect(int id) const {
    for (const Item& it : m_items)
        if (it.id == id) return it.rect;
    return {};
}

void FlatToolBar::ApplyTheme() {
    const Theme& t = theme::Current();
    for (Item& it : m_items) {
        if (it.sep || it.stretch) continue;
        wxColour c = it.role == RoleAccent ? t.accent : it.role == RoleSuccess ? t.success
                   : it.role == RoleError  ? t.error  : t.subtext;
        it.bmp = MakeIcon(it.icon, c, 16);
    }
    SetBackgroundColour(t.panel);
    Relayout();
    Refresh();
}

void FlatToolBar::Relayout() {
    wxClientDC dc(this);
    dc.SetFont(GetFont());
    const int h = GetClientSize().y, pad = FromDIP(8), icon = FromDIP(16), btnH = FromDIP(28);
    int x = FromDIP(6), fixed = 0, stretches = 0;
    for (const Item& it : m_items) {
        if (it.stretch) { ++stretches; continue; }
        if (it.sep) { fixed += FromDIP(13); continue; }
        fixed += pad * 2 + icon + (it.label.empty() ? 0 : FromDIP(6) + dc.GetTextExtent(it.label).x) + FromDIP(2);
    }
    int spare = std::max(0, GetClientSize().x - fixed - FromDIP(12));
    for (Item& it : m_items) {
        if (it.stretch) {
            x += stretches ? spare / stretches : 0;
            continue;
        }
        if (it.sep) {
            it.rect = wxRect(x + FromDIP(6), (h - FromDIP(18)) / 2, 1, FromDIP(18));
            x += FromDIP(13);
            continue;
        }
        int w = pad * 2 + icon + (it.label.empty() ? 0 : FromDIP(6) + dc.GetTextExtent(it.label).x);
        it.rect = wxRect(x, (h - btnH) / 2, w, btnH);
        x += w + FromDIP(2);
    }
}

int FlatToolBar::Hit(const wxPoint& p) const {
    for (size_t i = 0; i < m_items.size(); ++i)
        if (!m_items[i].sep && !m_items[i].stretch && m_items[i].rect.Contains(p)) return static_cast<int>(i);
    return -1;
}

void FlatToolBar::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    const Theme& t = theme::Current();
    const wxSize sz = GetClientSize();
    dc.SetBackground(wxBrush(t.panel));
    dc.Clear();
    if (m_border) {
        dc.SetPen(wxPen(t.border));
        dc.DrawLine(0, sz.y - 1, sz.x, sz.y - 1);
    }
    dc.SetFont(GetFont());
    const int pad = FromDIP(8), icon = FromDIP(16);
    for (size_t i = 0; i < m_items.size(); ++i) {
        const Item& it = m_items[i];
        if (it.stretch) continue;
        if (it.sep) {
            dc.SetPen(wxPen(t.border));
            dc.DrawLine(it.rect.x, it.rect.y, it.rect.x, it.rect.GetBottom());
            continue;
        }
        if (it.enabled && static_cast<int>(i) == m_hover) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(static_cast<int>(i) == m_pressed ? t.selection : t.hover));
            dc.DrawRoundedRectangle(it.rect, FromDIP(5));
        }
        wxBitmap bmp = it.bmp.GetBitmapFor(this);
        if (!it.enabled) bmp = bmp.ConvertToDisabled(t.dark ? 60 : 255);
        dc.DrawBitmap(bmp, it.rect.x + pad, it.rect.y + (it.rect.height - icon) / 2, true);
        if (!it.label.empty()) {
            dc.SetTextForeground(it.enabled ? t.text : t.muted);
            wxRect lr(it.rect.x + pad + icon + FromDIP(6), it.rect.y, it.rect.width, it.rect.height);
            dc.DrawLabel(it.label, lr, wxALIGN_LEFT | wxALIGN_CENTER_VERTICAL);
        }
    }
}

void FlatToolBar::OnMouse(wxMouseEvent& e) {
    const int hit = Hit(e.GetPosition());
    const wxEventType type = e.GetEventType();
    if (type == wxEVT_MOTION || type == wxEVT_LEAVE_WINDOW) {
        int h = type == wxEVT_LEAVE_WINDOW ? -1 : hit;
        if (h != m_hover) {
            m_hover = h;
            if (type == wxEVT_LEAVE_WINDOW) m_pressed = -1;
            SetToolTip(h >= 0 ? m_items[h].tip : wxString());
            Refresh();
        }
    } else if (type == wxEVT_LEFT_DOWN) {
        m_pressed = hit;
        Refresh();
    } else if (type == wxEVT_LEFT_UP) {
        int pressed = m_pressed;
        m_pressed = -1;
        Refresh();
        if (hit >= 0 && hit == pressed && m_items[hit].enabled) {
            wxCommandEvent ev(wxEVT_MENU, m_items[hit].id);
            ev.SetEventObject(this);
            wxPostEvent(wxGetTopLevelParent(this), ev);
        }
    }
}
