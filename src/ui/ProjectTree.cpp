#include "ui/ProjectTree.h"

#include "theme/Theme.h"
#include "ui/Icons.h"
#include "util/Platform.h"

#include <wx/clipbrd.h>
#include <wx/dir.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/textdlg.h>

namespace {

enum { kImgFolder = 0, kImgFile = 1 };
enum { ID_OPEN = wxID_HIGHEST + 500, ID_NEWFILE, ID_NEWDIR, ID_RENAME, ID_DELETE, ID_COPYPATH, ID_REVEAL, ID_REFRESH };

int CmpNoCaseFn(const wxString& a, const wxString& b) { return a.CmpNoCase(b); }

bool Hidden(const wxString& name) {
    return name == ".git" || name == ".DS_Store" || name == "Thumbs.db" || name == ".svn" || name == ".hg";
}

}  // namespace

ProjectTree::ProjectTree(wxWindow* parent)
    : wxTreeCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                 wxTR_HAS_BUTTONS | wxTR_NO_LINES | wxTR_FULL_ROW_HIGHLIGHT | wxTR_TWIST_BUTTONS | wxTR_SINGLE |
                     wxBORDER_NONE) {
    SetFont(theme::UiFont());
    SetIndent(FromDIP(12));
    Bind(wxEVT_TREE_ITEM_EXPANDING, [this](wxTreeEvent& e) {
        if (Data* d = DataOf(e.GetItem()); d && d->dir && !d->populated) Populate(e.GetItem());
    });
    Bind(wxEVT_TREE_ITEM_ACTIVATED, [this](wxTreeEvent& e) {
        Data* d = DataOf(e.GetItem());
        if (!d) return;
        if (d->dir) Toggle(e.GetItem());
        else if (onOpen) onOpen(d->path);
    });
    Bind(wxEVT_TREE_ITEM_MENU, &ProjectTree::OnContextMenu, this);
    ApplyTheme();
}

ProjectTree::Data* ProjectTree::DataOf(const wxTreeItemId& id) const {
    return id.IsOk() ? static_cast<Data*>(GetItemData(id)) : nullptr;
}

void ProjectTree::ApplyTheme() {
    const Theme& t = theme::Current();
    SetBackgroundColour(t.panel);
    SetForegroundColour(t.text);
    wxVector<wxBitmapBundle> images;
    images.push_back(MakeIcon(Icon::Folder, t.accent, 16));
    images.push_back(MakeIcon(Icon::File, t.subtext, 16));
    SetImages(images);
    Refresh();
}

void ProjectTree::SetRoot(const wxString& dir) {
    DeleteAllItems();
    m_root = dir;
    if (dir.empty()) return;
    wxString name = wxFileName::DirName(dir).GetDirCount() ? wxFileName::DirName(dir).GetDirs().Last() : dir;
    wxTreeItemId root = AddRoot(name, kImgFolder, -1, new Data(dir, true));
    SetItemBold(root);
    Populate(root);
    Expand(root);
}

void ProjectTree::Populate(const wxTreeItemId& id) {
    Data* d = DataOf(id);
    if (!d || !d->dir) return;
    d->populated = true;
    DeleteChildren(id);
    wxDir dir(d->path);
    if (!dir.IsOpened()) return;
    wxArrayString dirs, files;
    wxString name;
    for (bool ok = dir.GetFirst(&name, wxEmptyString, wxDIR_DIRS | wxDIR_HIDDEN); ok; ok = dir.GetNext(&name))
        if (!Hidden(name)) dirs.Add(name);
    for (bool ok = dir.GetFirst(&name, wxEmptyString, wxDIR_FILES | wxDIR_HIDDEN); ok; ok = dir.GetNext(&name))
        if (!Hidden(name)) files.Add(name);
    dirs.Sort(CmpNoCaseFn);
    files.Sort(CmpNoCaseFn);
    const wxString sep(wxFileName::GetPathSeparator());
    for (const wxString& n : dirs) {
        wxTreeItemId c = AppendItem(id, n, kImgFolder, -1, new Data(d->path + sep + n, true));
        SetItemHasChildren(c, true);  // isi dibaca nanti saat di-expand
    }
    for (const wxString& n : files) AppendItem(id, n, kImgFile, -1, new Data(d->path + sep + n, false));
    if (dirs.empty() && files.empty()) SetItemHasChildren(id, false);
}

void ProjectTree::CollectExpanded(const wxTreeItemId& id, std::set<wxString>& out) {
    Data* d = DataOf(id);
    if (!d || !d->dir || !IsExpanded(id)) return;
    out.insert(d->path);
    wxTreeItemIdValue cookie;
    for (wxTreeItemId c = GetFirstChild(id, cookie); c.IsOk(); c = GetNextChild(id, cookie)) CollectExpanded(c, out);
}

void ProjectTree::Reexpand(const wxTreeItemId& id, const std::set<wxString>& paths) {
    wxTreeItemIdValue cookie;
    for (wxTreeItemId c = GetFirstChild(id, cookie); c.IsOk(); c = GetNextChild(id, cookie)) {
        Data* d = DataOf(c);
        if (d && d->dir && paths.count(d->path)) {
            Expand(c);
            Reexpand(c, paths);
        }
    }
}

void ProjectTree::RefreshTree() {
    wxTreeItemId root = GetRootItem();
    if (!root.IsOk()) return;
    std::set<wxString> expanded;
    CollectExpanded(root, expanded);
    Freeze();
    Populate(root);
    Expand(root);
    Reexpand(root, expanded);
    Thaw();
}

wxString ProjectTree::TargetDir(const wxTreeItemId& id) const {
    Data* d = DataOf(id);
    if (!d) return m_root;
    return d->dir ? d->path : wxFileName(d->path).GetPath();
}

void ProjectTree::OnContextMenu(wxTreeEvent& e) {
    wxTreeItemId id = e.GetItem();
    if (!id.IsOk()) id = GetRootItem();
    Data* d = DataOf(id);
    if (!d) return;
    SelectItem(id);
    const bool isRoot = id == GetRootItem();
    wxMenu m;
    if (!d->dir) m.Append(ID_OPEN, "Buka");
    m.Append(ID_NEWFILE, "File baru…");
    m.Append(ID_NEWDIR, "Folder baru…");
    m.AppendSeparator();
    if (!isRoot) {
        m.Append(ID_RENAME, "Ganti nama…");
        m.Append(ID_DELETE, "Hapus (ke Trash)…");
        m.AppendSeparator();
    }
    m.Append(ID_COPYPATH, "Salin path");
#if defined(__WXOSX__)
    m.Append(ID_REVEAL, "Tampilkan di Finder");
#elif defined(__WXMSW__)
    m.Append(ID_REVEAL, "Tampilkan di Explorer");
#else
    m.Append(ID_REVEAL, "Buka folder");
#endif
    m.Append(ID_REFRESH, "Segarkan");

    const wxString path = d->path;
    const wxString target = TargetDir(id);
    const wxString sep(wxFileName::GetPathSeparator());
    switch (GetPopupMenuSelectionFromUser(m, e.GetPoint())) {
        case ID_OPEN:
            if (onOpen) onOpen(path);
            break;
        case ID_NEWFILE: {
            wxString name = wxGetTextFromUser("Nama file baru:", "File baru", wxEmptyString, this);
            if (name.empty()) break;
            wxString full = target + sep + name;
            if (wxFileName::Exists(full)) { wxMessageBox("Sudah ada: " + name, "turboIDE", wxICON_WARNING, this); break; }
            wxFileName::Mkdir(wxFileName(full).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
            wxFile f;
            if (!f.Create(full)) { wxMessageBox("Gagal membuat file.", "turboIDE", wxICON_ERROR, this); break; }
            f.Close();
            RefreshTree();
            if (onOpen) onOpen(full);
            break;
        }
        case ID_NEWDIR: {
            wxString name = wxGetTextFromUser("Nama folder baru:", "Folder baru", wxEmptyString, this);
            if (name.empty()) break;
            if (!wxFileName::Mkdir(target + sep + name, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL))
                wxMessageBox("Gagal membuat folder.", "turboIDE", wxICON_ERROR, this);
            RefreshTree();
            break;
        }
        case ID_RENAME: {
            wxString old = wxFileName(path).GetFullName();
            wxString name = wxGetTextFromUser("Nama baru:", "Ganti nama", old, this);
            if (name.empty() || name == old) break;
            wxString to = wxFileName(path).GetPath() + sep + name;
            if (wxFileName::Exists(to)) { wxMessageBox("Sudah ada: " + name, "turboIDE", wxICON_WARNING, this); break; }
            if (!wxRenameFile(path, to, false)) { wxMessageBox("Gagal mengganti nama.", "turboIDE", wxICON_ERROR, this); break; }
            if (onRenamed) onRenamed(path, to);
            RefreshTree();
            break;
        }
        case ID_DELETE: {
            wxString name = wxFileName(path).GetFullName();
            if (wxMessageBox("Pindahkan '" + name + "' ke Trash?", "Hapus", wxYES_NO | wxICON_QUESTION, this) != wxYES) break;
            wxString err;
            bool ok = platform::MoveToTrash(path, &err);
            if (!ok && wxMessageBox("Trash tidak tersedia (" + err + ").\nHapus PERMANEN '" + name + "'?", "Hapus",
                                    wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) == wxYES)
                ok = d->dir ? wxFileName::Rmdir(path, wxPATH_RMDIR_RECURSIVE) : wxRemoveFile(path);
            if (ok && onDeleted) onDeleted(path);
            RefreshTree();
            break;
        }
        case ID_COPYPATH:
            if (wxTheClipboard->Open()) {
                wxTheClipboard->SetData(new wxTextDataObject(path));
                wxTheClipboard->Close();
            }
            break;
        case ID_REVEAL:
            platform::RevealInFileManager(path);
            break;
        case ID_REFRESH:
            RefreshTree();
            break;
        default:
            break;
    }
}
