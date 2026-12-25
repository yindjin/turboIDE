#include "ui/ProjectTree.h"

#include "editor/FileIO.h"
#include "theme/Theme.h"
#include "ui/Icons.h"
#include "util/Platform.h"

#include <wx/clipbrd.h>
#include <wx/dir.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/textdlg.h>

#ifndef __WXMSW__
#include <dirent.h>
#include <sys/stat.h>
#endif

#include <algorithm>
#include <vector>

namespace {

enum { kImgFolder = 0, kImgFile = 1 };
enum { ID_OPEN = wxID_HIGHEST + 500, ID_NEWFILE, ID_NEWDIR, ID_RENAME, ID_DELETE, ID_COPYPATH, ID_REVEAL, ID_REFRESH };

bool Hidden(const wxString& name) {
    return name == ".git" || name == ".DS_Store" || name == "Thumbs.db" || name == ".svn" || name == ".hg";
}

wxString Join(const wxString& dir, const wxString& name) {
    return wxFileName::IsPathSeparator(dir.Last()) ? dir + name : dir + wxFileName::GetPathSeparator() + name;
}

struct Entry {
    wxString name;
    bool dir;
};

// Urutan tampil: folder dulu, lalu nama tanpa membedakan huruf besar/kecil.
int Compare(const Entry& a, const Entry& b) {
    if (a.dir != b.dir) return a.dir ? -1 : 1;
    const int c = a.name.CmpNoCase(b.name);
    return c != 0 ? c : a.name.Cmp(b.name);
}

// Tidak bisa dibaca = kosong. Tanpa stat per file (jenisnya sudah ikut dari sistem), jadi folder
// besar dan drive jaringan tetap ringan dibaca ulang.
std::vector<Entry> ListDir(const wxString& path) {
    std::vector<Entry> out;
    const auto add = [&out](const wxString& name, bool dir) {
        if (!name.empty() && !Hidden(name)) out.push_back({name, dir});
    };
#ifdef __WXMSW__
    wxLogNull quiet;  // folder tanpa izin baca jangan memunculkan dialog error
    wxDir d(path);
    wxString name;
    if (!d.IsOpened()) return out;
    for (bool ok = d.GetFirst(&name, wxEmptyString, wxDIR_DIRS | wxDIR_HIDDEN); ok; ok = d.GetNext(&name)) add(name, true);
    for (bool ok = d.GetFirst(&name, wxEmptyString, wxDIR_FILES | wxDIR_HIDDEN); ok; ok = d.GetNext(&name)) add(name, false);
#else
    DIR* d = opendir(path.fn_str());
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        const wxString name(e->d_name, wxConvFile);
        if (name == "." || name == "..") continue;
        bool dir = e->d_type == DT_DIR;
        if (e->d_type == DT_LNK || e->d_type == DT_UNKNOWN) {
            struct stat st;
            dir = fstatat(dirfd(d), e->d_name, &st, 0) == 0 && S_ISDIR(st.st_mode);
        }
        add(name, dir);
    }
    closedir(d);
#endif
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return Compare(a, b) < 0; });
    return out;
}

}  // namespace

ProjectTree::ProjectTree(wxWindow* parent)
    : wxTreeCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                 wxTR_HAS_BUTTONS | wxTR_NO_LINES | wxTR_FULL_ROW_HIGHLIGHT | wxTR_TWIST_BUTTONS | wxTR_SINGLE |
                     wxBORDER_NONE) {
    SetFont(theme::UiFont());
    SetIndent(FromDIP(12));
    Bind(wxEVT_TREE_ITEM_EXPANDING, [this](wxTreeEvent& e) {
        if (!FolderOf(e.GetItem())) return;
        const wxString path = PathOf(e.GetItem());
        ReadFolder(e.GetItem(), path);
        SyncChildren(e.GetItem(), path, false);  // subfolder yang dulu terbuka ikut tampil lagi
    });
    Bind(wxEVT_TREE_ITEM_ACTIVATED, [this](wxTreeEvent& e) {
        if (!e.GetItem().IsOk()) return;
        if (FolderOf(e.GetItem())) Toggle(e.GetItem());
        else if (onOpen) onOpen(PathOf(e.GetItem()));
    });
    Bind(wxEVT_TREE_ITEM_MENU, &ProjectTree::OnContextMenu, this);
    ApplyTheme();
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
    const wxFileName fn = wxFileName::DirName(dir);
    auto* folder = new Folder;
    folder->openEmpty = true;  // langsung terbuka begitu isinya terbaca
    SetItemBold(AddRoot(fn.GetDirCount() ? fn.GetDirs().Last() : dir, kImgFolder, -1, folder));
    RefreshTree();
}

// --- isi folder -----------------------------------------------------------------

ProjectTree::Folder* ProjectTree::FolderOf(const wxTreeItemId& id) const {
    return id.IsOk() ? static_cast<Folder*>(GetItemData(id)) : nullptr;
}

wxString ProjectTree::PathOf(const wxTreeItemId& id) const {
    const wxTreeItemId parent = GetItemParent(id);
    return parent.IsOk() ? Join(PathOf(parent), GetItemText(id)) : m_root;
}

wxTreeItemId ProjectTree::ItemAt(const wxString& path) const {
    wxTreeItemId id = GetRootItem();
    for (wxString at = m_root; id.IsOk() && at != path;) {
        wxTreeItemIdValue cookie;
        wxTreeItemId c = GetFirstChild(id, cookie);
        for (; c.IsOk(); c = GetNextChild(id, cookie)) {
            const wxString p = Join(at, GetItemText(c));
            if (p != path && !path.StartsWith(Join(p, wxEmptyString))) continue;
            at = p;
            break;
        }
        id = c;
    }
    return id;
}

void ProjectTree::Poll() {
    if (GetRootItem().IsOk()) Sync(GetRootItem(), m_root, false);
}

void ProjectTree::RefreshTree() {
    if (GetRootItem().IsOk()) Sync(GetRootItem(), m_root, true);
}

void ProjectTree::Sync(const wxTreeItemId& id, const wxString& path, bool force) {
    const Folder* f = FolderOf(id);
    if (force || f->recheck > 0 || DirStamp(path) != f->stamp) {
        const bool wasEmpty = f->openEmpty;
        ReadFolder(id, path);
        if (wasEmpty && !f->openEmpty) Expand(id);
    }
    SyncChildren(id, path, force);
}

void ProjectTree::SyncChildren(const wxTreeItemId& id, const wxString& path, bool force) {
    wxTreeItemIdValue cookie;
    for (wxTreeItemId c = GetFirstChild(id, cookie); c.IsOk(); c = GetNextChild(id, cookie)) {
        const Folder* f = FolderOf(c);
        if (!f) break;  // folder selalu di atas file
        if (f->openEmpty || IsExpanded(c)) Sync(c, Join(path, GetItemText(c)), force);
    }
}

// Cocokkan item tree dengan isi folder di disk. Hanya item yang berbeda yang disentuh, jadi pilihan,
// posisi gulir, dan subfolder yang terbuka tetap seperti semula.
void ProjectTree::ReadFolder(const wxTreeItemId& id, const wxString& path) {
    Folder* f = FolderOf(id);
    const long long stamp = DirStamp(path);  // sebelum dibaca: perubahan di tengah jalan terlihat di cek berikutnya
    if (stamp != f->stamp) {
        f->stamp = stamp;
        f->recheck = 3;  // jam sebagian disk hanya setelitian 1–2 detik: baca lagi dua kali setelah ini
    }
    if (f->recheck > 0) --f->recheck;

    const std::vector<Entry> now = ListDir(path);
    std::vector<wxTreeItemId> old;
    wxTreeItemIdValue cookie;
    for (wxTreeItemId c = GetFirstChild(id, cookie); c.IsOk(); c = GetNextChild(id, cookie)) old.push_back(c);

    bool frozen = false;
    const auto changing = [&] {
        if (!frozen) Freeze();
        frozen = true;
    };
    // Kedua daftar terurut sama, jadi cukup dijalani sekali berdampingan.
    size_t o = 0;
    wxTreeItemId prev;
    for (const Entry& e : now) {
        int c = 1;
        for (; o < old.size(); ++o) {
            c = Compare({GetItemText(old[o]), FolderOf(old[o]) != nullptr}, e);
            if (c >= 0) break;
            changing();
            Delete(old[o]);
        }
        if (o < old.size() && c == 0) {
            prev = old[o++];
            continue;
        }
        changing();
        const int image = e.dir ? kImgFolder : kImgFile;
        wxTreeItemData* data = e.dir ? new Folder : nullptr;
        prev = o == old.size() ? AppendItem(id, e.name, image, -1, data)
               : prev.IsOk()   ? InsertItem(id, prev, e.name, image, -1, data)
                               : PrependItem(id, e.name, image, -1, data);
        if (e.dir) SetItemHasChildren(prev);  // isinya dibaca nanti saat di-expand
    }
    for (; o < old.size(); ++o) {
        changing();
        Delete(old[o]);
    }
    f->openEmpty = now.empty();
    if (old.empty() || now.empty()) SetItemHasChildren(id, !now.empty());
    if (frozen) Thaw();
}

// --- menu konteks ---------------------------------------------------------------

void ProjectTree::OnContextMenu(wxTreeEvent& e) {
    const wxTreeItemId id = e.GetItem().IsOk() ? e.GetItem() : GetRootItem();
    if (!id.IsOk()) return;
    SelectItem(id);
    // Item bisa hilang selama menu atau dialog terbuka (Poll), jadi sesudah ini hanya path yang dipakai.
    const bool isRoot = id == GetRootItem(), isDir = FolderOf(id) != nullptr;
    const wxString path = PathOf(id);
    const wxString target = isDir ? path : wxFileName(path).GetPath();
    const auto refreshAndSelect = [this](const wxString& p) {
        RefreshTree();
        if (const wxTreeItemId item = ItemAt(p); item.IsOk()) SelectItem(item);
    };

    wxMenu m;
    if (!isDir) m.Append(ID_OPEN, "Buka");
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

    switch (GetPopupMenuSelectionFromUser(m, e.GetPoint())) {
        case ID_OPEN:
            if (onOpen) onOpen(path);
            break;
        case ID_NEWFILE: {
            wxString name = wxGetTextFromUser("Nama file baru:", "File baru", wxEmptyString, this);
            if (name.empty()) break;
            const wxString full = Join(target, name);
            if (wxFileName::Exists(full)) { wxMessageBox("Sudah ada: " + name, "turboIDE", wxICON_WARNING, this); break; }
            wxFileName::Mkdir(wxFileName(full).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
            wxFile f;
            if (!f.Create(full)) { wxMessageBox("Gagal membuat file.", "turboIDE", wxICON_ERROR, this); break; }
            f.Close();
            refreshAndSelect(full);
            if (onOpen) onOpen(full);
            break;
        }
        case ID_NEWDIR: {
            wxString name = wxGetTextFromUser("Nama folder baru:", "Folder baru", wxEmptyString, this);
            if (name.empty()) break;
            if (!wxFileName::Mkdir(Join(target, name), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL))
                wxMessageBox("Gagal membuat folder.", "turboIDE", wxICON_ERROR, this);
            refreshAndSelect(Join(target, name));
            break;
        }
        case ID_RENAME: {
            const wxString old = wxFileName(path).GetFullName();
            const wxString name = wxGetTextFromUser("Nama baru:", "Ganti nama", old, this);
            if (name.empty() || name == old) break;
            const wxString to = Join(wxFileName(path).GetPath(), name);
            if (wxFileName::Exists(to)) { wxMessageBox("Sudah ada: " + name, "turboIDE", wxICON_WARNING, this); break; }
            if (!wxRenameFile(path, to, false)) { wxMessageBox("Gagal mengganti nama.", "turboIDE", wxICON_ERROR, this); break; }
            if (onRenamed) onRenamed(path, to);
            refreshAndSelect(to);
            break;
        }
        case ID_DELETE: {
            const wxString name = wxFileName(path).GetFullName();
            if (wxMessageBox("Pindahkan '" + name + "' ke Trash?", "Hapus", wxYES_NO | wxICON_QUESTION, this) != wxYES) break;
            wxString err;
            bool ok = platform::MoveToTrash(path, &err);
            if (!ok && wxMessageBox("Trash tidak tersedia (" + err + ").\nHapus PERMANEN '" + name + "'?", "Hapus",
                                    wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) == wxYES)
                ok = isDir ? wxFileName::Rmdir(path, wxPATH_RMDIR_RECURSIVE) : wxRemoveFile(path);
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
