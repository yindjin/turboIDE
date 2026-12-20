#pragma once
#include <wx/stc/stc.h>

#include <functional>
#include <string>
#include <vector>

// Riwayat chat di Scintilla read-only (tanpa HTML renderer): markdown ringan
// (blok kode, `inline`, heading) diwarnai saat streaming.
class ChatView : public wxStyledTextCtrl {
public:
    enum CodeAction { InsertAtCursor, ReplaceSelection, CopyCode };

    explicit ChatView(wxWindow* parent);
    void ApplyTheme();
    void AddUser(const wxString& text);
    void BeginAssistant(const wxString& name);
    void AppendAssistant(const std::string& utf8);
    void EndAssistant();
    void AddInfo(const std::string& utf8);
    void AddError(const std::string& utf8);
    void ClearChat();

    std::function<void(const wxString& code, CodeAction action)> onCodeAction;

private:
    struct Block {
        int start, end;
    };
    void AppendStyled(const std::string& s, int style);
    void EnsureNewline();
    void RestyleTail();
    void StyleProse(int a, const std::string& line);
    void TrimHistory();
    int BlockAt(int pos) const;
    void OnContextMenu(wxContextMenuEvent& e);

    std::vector<Block> m_blocks;
    int m_lineStart = 0;
    int m_codeStart = 0;
    bool m_inCode = false;
    bool m_streaming = false;
};
