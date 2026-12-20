#pragma once
#include <wx/treectrl.h>

#include <functional>
#include <set>

// Tree folder proyek yang lazy: isi folder baru dibaca saat di-expand.
class ProjectTree : public wxTreeCtrl {
public:
    explicit ProjectTree(wxWindow* parent);

    void SetRoot(const wxString& dir);
    const wxString& Root() const { return m_root; }
    void RefreshTree();
    void ApplyTheme();

    std::function<void(const wxString&)> onOpen;
    std::function<void(const wxString& from, const wxString& to)> onRenamed;
    std::function<void(const wxString&)> onDeleted;

private:
    class Data : public wxTreeItemData {
    public:
        Data(const wxString& p, bool d) : path(p), dir(d) {}
        wxString path;
        bool dir;
        bool populated = false;
    };
    Data* DataOf(const wxTreeItemId& id) const;
    void Populate(const wxTreeItemId& id);
    void CollectExpanded(const wxTreeItemId& id, std::set<wxString>& out);
    void Reexpand(const wxTreeItemId& id, const std::set<wxString>& paths);
    void OnContextMenu(wxTreeEvent& e);
    wxString TargetDir(const wxTreeItemId& id) const;

    wxString m_root;
};
