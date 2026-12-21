#pragma once
#include "ui/Icons.h"

#include <wx/window.h>

#include <vector>

// Toolbar datar yang digambar sendiri. Klik tombol mengirim wxEVT_MENU dengan
// id yang sama seperti item menu, jadi handler-nya cukup satu.
class FlatToolBar : public wxWindow {
public:
    enum Role { RoleText, RoleAccent, RoleSuccess, RoleError };

    explicit FlatToolBar(wxWindow* parent, bool bottomBorder = true);
    void AddTool(int id, Icon icon, const wxString& label, const wxString& tip, Role role = RoleText);
    void AddSeparator();
    void AddStretch();
    void EnableTool(int id, bool enable);
    wxRect ToolRect(int id) const;  // posisi tombol (mis. untuk menu drop-down di bawahnya)
    void ApplyTheme();

private:
    struct Item {
        int id = 0;
        Icon icon = Icon::New;
        wxString label, tip;
        Role role = RoleText;
        bool enabled = true, sep = false, stretch = false;
        wxRect rect;
        wxBitmapBundle bmp;
    };
    void Relayout();
    int Hit(const wxPoint& p) const;
    void OnPaint(wxPaintEvent&);
    void OnMouse(wxMouseEvent& e);

    std::vector<Item> m_items;
    int m_hover = -1, m_pressed = -1;
    bool m_border = true;
};
