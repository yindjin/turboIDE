#pragma once
#include <wx/treectrl.h>

#include <functional>

// Tree folder proyek yang lazy: isi folder baru dibaca saat di-expand.
//
// File yang dibuat, dihapus, atau diganti namanya oleh program lain ikut tampil: Poll() menanyakan
// waktu-ubah tiap folder yang sedang terbuka (satu stat per folder) dan hanya folder yang berubah
// yang dibaca ulang. Sengaja tanpa watcher OS: tidak ada thread atau handle tambahan, folder tidak
// terkunci di Windows, dan tetap bekerja di drive jaringan.
class ProjectTree : public wxTreeCtrl {
public:
    explicit ProjectTree(wxWindow* parent);

    void SetRoot(const wxString& dir);
    const wxString& Root() const { return m_root; }
    void Poll();         // cek ringan, dipanggil berkala
    void RefreshTree();  // baca ulang semua folder yang terbuka sekarang juga
    void ApplyTheme();

    std::function<void(const wxString&)> onOpen;
    std::function<void(const wxString& from, const wxString& to)> onRenamed;
    std::function<void(const wxString&)> onDeleted;

private:
    // Hanya folder yang punya data; item tanpa data = file. Path disusun dari teks item (PathOf),
    // tidak disimpan per item.
    struct Folder : wxTreeItemData {
        bool openEmpty = false;  // sedang dibuka tetapi kosong: tampilkan isinya begitu ada
        int recheck = 0;         // sisa baca ulang setelah berubah (lihat Sync)
        long long stamp = -2;    // DirStamp saat isinya terakhir dibaca; -2 = belum pernah
    };
    Folder* FolderOf(const wxTreeItemId& id) const;
    wxString PathOf(const wxTreeItemId& id) const;
    wxTreeItemId ItemAt(const wxString& path) const;
    void Sync(const wxTreeItemId& id, const wxString& path, bool force);
    void SyncChildren(const wxTreeItemId& id, const wxString& path, bool force);
    void ReadFolder(const wxTreeItemId& id, const wxString& path);
    void OnContextMenu(wxTreeEvent& e);

    wxString m_root;
};
