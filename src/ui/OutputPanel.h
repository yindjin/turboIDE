#pragma once
#include "build/Runner.h"

#include <wx/panel.h>

#include <functional>
#include <map>
#include <vector>
#include <string>

class wxStyledTextCtrl;
class wxStyledTextEvent;
class wxTextCtrl;
class FlatToolBar;

// Panel output compile/run: Scintilla read-only (dibatasi 5.000 baris) +
// baris input stdin. Baris error bisa diklik untuk lompat ke file:baris.
class OutputPanel : public wxPanel, public OutputSink {
public:
    explicit OutputPanel(wxWindow* parent);

    void Clear();
    void AppendChunks(const std::vector<OutChunk>& chunks) override;
    void Append(const std::string& utf8, int style) override;
    void AppendLine(const std::string& utf8, int style, const ErrorLoc* loc = nullptr) override;
    void SetRunning(bool running) override;
    void Info(const wxString& text, int style = kOutInfo);
    void ApplyTheme();
    void FocusInput();
    const std::vector<ErrorLoc>& Errors() const { return m_errors; }
    wxString Text() const;

    std::function<void(const wxString&)> onInput;
    std::function<void()> onEof;
    std::function<void()> onStop;
    std::function<void(const ErrorLoc&)> onJump;

private:
    void Trim();
    void Jump(int pos);

    wxStyledTextCtrl* m_view;
    wxTextCtrl* m_input;
    FlatToolBar* m_tools;
    std::map<int, ErrorLoc> m_links;  // nomor baris absolut → lokasi
    std::vector<ErrorLoc> m_errors;
    int m_trimmed = 0;
    bool m_running = false;
};
