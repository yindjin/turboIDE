#pragma once
#include "term/Pty.h"
#include "term/TermText.h"
#include "term/VtScreen.h"

#include <wx/bitmap.h>
#include <wx/font.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>
#include <wx/window.h>

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

// Terminal di dalam jendela: menggambar VtScreen, meneruskan tombol & mouse, dan menjalankan satu sesi Pty.
class TermView : public wxWindow {
public:
    explicit TermView(wxWindow* parent);

    void Run(const PtyCommand& c);  // sesi baru; yang lama ditutup
    void Restart() { Run(m_cmd); }
    bool Running() const { return m_pty.Running(); }
    bool Busy() const { return m_pty.Busy(); }  // ada program yang berjalan di dalam shell
    long QuietFor() const { return m_sinceOutput.Time(); }  // milidetik sejak keluaran terakhir
    int Columns() const { return m_vt.Cols(); }

    void Paste(const wxString& text);
    void Edit(int id);  // wxID_COPY, wxID_PASTE, wxID_SELECTALL
    void ApplyTheme();
    wxString Text() const;  // seluruh riwayat dan layar

    std::function<void(const wxString&)> onTitle;
    std::function<void(const wxString&)> onLink;

protected:
    bool ClaimsKeyBeforeAccelerator(const wxKeyEvent& e, int command) const override;

private:
    void OnPaint(wxPaintEvent&);
    void OnSize(wxSizeEvent& e);
    void OnFocus(wxFocusEvent& e);
    void OnKeyDown(wxKeyEvent& e);
    void OnChar(wxKeyEvent& e);
    void OnMouse(wxMouseEvent& e);
    void OnWheel(wxMouseEvent& e);
    void OnContextMenu(wxContextMenuEvent&);
    void OnTimer(wxTimerEvent& e);

    // Sesi
    void Begin();
    void TypeWhenReady();
    void Ended(const wxString& why);
    void Output(const char* data, size_t n);
    void Send(const std::string& bytes);  // ketikan pengguna: tampilan kembali ke baris terbaru
    std::string Encode(const wxKeyEvent& e) const;

    // Tampilan
    void Measure();  // ukuran sel dari font editor
    void FitGrid();  // kolom & baris dari ukuran jendela
    void Flush();    // tampilkan perubahan yang terkumpul
    void Repaint(const wxRect& box);
    void RepaintAll() { Repaint(wxRect(GetClientSize())); }
    void Paint(wxDC& dc, const wxRect& box);
    void DrawRow(wxDC& dc, int y, int top);
    void DrawCells(wxDC& dc, const VtScreen::Row& r, int from, int to, int top, uint32_t fg, uint32_t bg);
    bool DrawGraphic(wxDC& dc, char32_t c, const wxRect& box, uint32_t ink, uint32_t bg);
#ifdef __WXMSW__
    size_t FontFor(wxDC& dc, char32_t c);
#endif
    wxRect Thumb() const;  // pegangan gulir; kosong bila tidak ada riwayat
    int X(int col) const { return m_pad + wxRound(col * m_cellW); }
    int Y(int row) const { return m_pad + row * m_cellH; }
    void RefreshLines(long long from, long long to);
    void ScrollTo(long long top);
    long long Top() const {  // m_top bisa sudah di luar riwayat: program boleh menghapusnya kapan saja
        return m_follow ? m_vt.ScreenLine() : std::clamp(m_top, m_vt.FirstLine(), m_vt.ScreenLine());
    }

    // Mouse & seleksi
    TermPos CellAt(const wxPoint& p) const;
    TermPos EdgeAt(const wxPoint& p) const;  // batas antar sel terdekat
    bool MouseToProgram(const wxMouseEvent& e) const;
    void ReportMouse(int button, bool press, const TermPos& at, const wxMouseEvent& e);
    void Select(TermPos a, TermPos b);
    bool HasSelection() const { return !(m_sel.from == m_sel.to); }
    void CopySelection(bool primary);
    void PasteClipboard(bool primary);
    void Release();

    VtScreen m_vt{80, 24};
    Pty m_pty;
    PtyCommand m_cmd;
    std::string m_typed;     // belum diketikkan: shell belum siap
    bool m_fitted = false;   // ukuran jendela sudah diketahui
    bool m_pending = false;  // Run() dipanggil sebelum itu
    wxStopWatch m_sinceStart, m_sinceOutput, m_sinceFrame, m_syncing, m_sinceBell;

    wxFont m_fonts[4];  // indeks: 1 = tebal, 2 = miring
    double m_cellW = 8;
    int m_cellH = 16, m_ascent = 12, m_pad = 4, m_bar = 8;
    bool m_even[4] = {};  // semua huruf font itu selebar sel, jadi boleh digambar sekaligus
#ifdef __WXOSX__
    wxBitmap m_canvas;  // isi jendela, dipasang langsung ke layer (platform::ShowBitmap)
    wxRect m_dirty;     // bagian kanvas yang belum digambar ulang
    wxChar m_heldKey = 0;  // tombol terakhir yang ditekan
    std::string m_held;    // huruf yang dihasilkannya, dikirim lagi selama tombolnya ditahan
#endif
#ifdef __WXMSW__
    // GDI tidak mencari pengganti untuk simbol yang tidak ada di font editor (⎿ ❯ ✻ …), jadi dipilih sendiri.
    struct Fallback { wxFont font; int ascent; };
    std::vector<Fallback> m_fallbacks;
    std::map<char32_t, size_t> m_fontFor;  // 0 = font editor, n = m_fallbacks[n - 1]
#endif
    VtScreen::Row m_scratch;
    wxRect m_thumb;

    long long m_top = 0;   // baris teratas saat pengguna menggulir ke riwayat
    bool m_follow = true;  // menampilkan baris terbaru
    bool m_wasAlt = false;
    TermRange m_sel;
    TermPos m_anchor, m_mouseCell{-1, -1};
    enum class Drag { None, Select, Scrollbar, Program } m_drag = Drag::None;
    int m_button = 0;  // tombol yang sedang dilaporkan ke program
    int m_wheel = 0;
    wxLongLong m_doubleClick = 0;

    wxTimer m_flush, m_resize, m_start;
};
