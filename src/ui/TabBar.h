#pragma once
#include <wx/window.h>

#include <functional>
#include <vector>

// Tab bar yang digambar sendiri (warna 100% dari tema). Hanya menyimpan judul;
// isi tab = dokumen Scintilla yang dikelola MainFrame.
class TabBar : public wxWindow {
public:
    explicit TabBar(wxWindow* parent);

    int Add(const wxString& title, const wxString& tooltip);
    void Remove(int idx);
    void Move(int from, int to);
    void SetActive(int idx);
    int Active() const { return m_active; }
    int Count() const { return static_cast<int>(m_tabs.size()); }
    void SetTitle(int idx, const wxString& title, const wxString& tooltip);
    void SetModified(int idx, bool modified);
    void ApplyTheme();

    std::function<void(int)> onSelect;
    std::function<void(int)> onClose;
    std::function<void(int, const wxPoint&)> onContext;
    std::function<void()> onNew;

private:
    struct Tab {
        wxString title, tooltip;
        bool modified = false;
        wxRect rect, close;
    };
    void Relayout();
    void EnsureVisible(int idx);
    int HitTab(const wxPoint& p) const;
    bool HitClose(int idx, const wxPoint& p) const;
    void OnPaint(wxPaintEvent&);
    void OnMouse(wxMouseEvent& e);

    std::vector<Tab> m_tabs;
    int m_active = -1, m_hover = -1;
    bool m_hoverClose = false;
    int m_scroll = 0, m_total = 0;
};
