#pragma once
#include <wx/frame.h>

#include <functional>
#include <vector>

class wxChoice;
class wxPanel;
class wxStaticText;
class wxStyledTextCtrl;

// Jendela riwayat git, baca-saja: grafik branch (git log --graph, 300 commit terakhir)
// atau pergerakan HEAD (git reflog). Klik commit → detail & file yang berubah; klik dua
// kali nama file → buka di editor. Data diambil saat dibuka / dimuat ulang, dan jendela
// dihancurkan saat ditutup — tidak ada yang berjalan di latar.
class GitHistoryFrame : public wxFrame {
public:
    GitHistoryFrame(wxWindow* parent, const wxString& root, std::function<void(const wxString&)> openFile);
    void SetRoot(const wxString& root);  // repo berganti → muat ulang
    void Reload();
    void ApplyTheme();

private:
    void ShowCommit(const wxString& hash);
    void OpenDetailLine(int line);

    wxString m_root;
    std::function<void(const wxString&)> m_openFile;
    wxPanel* m_panel;
    wxChoice* m_mode;
    wxStaticText* m_info;
    wxStyledTextCtrl* m_log;
    wxStyledTextCtrl* m_detail;
    std::vector<wxString> m_lineHash;  // hash per baris log ("" = baris grafik saja)
    wxString m_shown;
};
