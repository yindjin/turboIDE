#include "term/TermView.h"

#include "term/TermInput.h"
#include "theme/Theme.h"
#include "util/Platform.h"

#include <wx/clipbrd.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/dnd.h>
#include <wx/graphics.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/settings.h>
#include <wx/utils.h>

#include <algorithm>
#include <cstdlib>

namespace {

constexpr long kFrameMs = 16;  // paling cepat ±60 gambar per detik, sederas apa pun keluarannya
constexpr long kSyncMs = 150;  // batas menunggu program yang menahan tampilan (mode 2026)

// Garis kotak U+2500–257F: ketebalan lengan atas, kanan, bawah, kiri (1 tipis, 2 tebal). 0 = digambar oleh font.
constexpr uint16_t kBox[128] = {
    0x0101, 0x0202, 0x1010, 0x2020, 0,      0,      0,      0,      0,      0,      0,      0,      0x0110, 0x0210, 0x0120, 0x0220,
    0x0011, 0x0012, 0x0021, 0x0022, 0x1100, 0x1200, 0x2100, 0x2200, 0x1001, 0x1002, 0x2001, 0x2002, 0x1110, 0x1210, 0x2110, 0x1120,
    0x2120, 0x2210, 0x1220, 0x2220, 0x1011, 0x1012, 0x2011, 0x1021, 0x2021, 0x2012, 0x1022, 0x2022, 0x0111, 0x0112, 0x0211, 0x0212,
    0x0121, 0x0122, 0x0221, 0x0222, 0x1101, 0x1102, 0x1201, 0x1202, 0x2101, 0x2102, 0x2201, 0x2202, 0x1111, 0x1112, 0x1211, 0x1212,
    0x2111, 0x1121, 0x2121, 0x2112, 0x2211, 0x1122, 0x1221, 0x2212, 0x1222, 0x2122, 0x2221, 0x2222, 0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0x0110, 0x0011, 0x1001,
    0x1100, 0,      0,      0,      0x0001, 0x1000, 0x0100, 0x0010, 0x0002, 0x2000, 0x0200, 0x0020, 0x0201, 0x1020, 0x0102, 0x2010,
};

uint32_t Rgb(const wxColour& c) { return static_cast<uint32_t>(c.Red() << 16 | c.Green() << 8 | c.Blue()); }
wxColour Wx(uint32_t c) { return wxColour(c >> 16 & 255, c >> 8 & 255, c & 255); }

uint32_t Blend(uint32_t a, uint32_t b, uint32_t part) {  // part/256 bagian b
    uint32_t c = 0;
    for (int s : {16, 8, 0}) c |= ((a >> s & 255) * (256 - part) + (b >> s & 255) * part) / 256 << s;
    return c;
}

int Luminance(uint32_t c) {  // 0..1000, pendekatan gamma 2
    const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    return (r * r * 213 + g * g * 715 + b * b * 72) / 65025;
}

// Teks yang hampir sewarna latarnya digeser sampai terbaca, mis. CLI yang masih bertema gelap di tema White.
uint32_t Readable(uint32_t fg, uint32_t bg) {
    const int back = Luminance(bg) + 50;
    const bool darkBack = back < 230;
    uint32_t c = fg;
    for (uint32_t i = 1; i <= 8; ++i) {
        const int front = Luminance(c) + 50;
        if (std::max(front, back) * 10 >= std::min(front, back) * (darkBack ? 30 : 45)) break;
        c = Blend(fg, darkBack ? 0xFFFFFF : 0, i * 32);
    }
    return c;
}

bool SameLook(const VtScreen::Style& a, const VtScreen::Style& b) {
    constexpr int width = VtScreen::kWide | VtScreen::kTail;
    return a.fg == b.fg && a.bg == b.bg && a.link == b.link && (a.flags | width) == (b.flags | width);
}

wxString QuotePaths(const wxArrayString& files) {
    wxString s;
    for (const wxString& f : files) s += platform::QuotePath(f) + " ";
    return s;
}

class PathDrop : public wxFileDropTarget {
public:
    explicit PathDrop(TermView* v) : m_view(v) {}
    bool OnDropFiles(wxCoord, wxCoord, const wxArrayString& files) override {
        m_view->SetFocus();
        m_view->Paste(QuotePaths(files));
        return true;
    }

private:
    TermView* m_view;
};

}  // namespace

TermView::TermView(wxWindow* parent)
    : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS | wxBORDER_NONE),
      m_flush(this), m_resize(this), m_start(this) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
#ifdef __WXOSX__
    platform::ShowBitmap(this, wxNullBitmap);
#endif
    SetCursor(wxCursor(wxCURSOR_IBEAM));
    SetDropTarget(new PathDrop(this));
    m_vt.program = "turboIDE(" TURBO_VERSION ")";
#ifdef __WXMSW__
    m_vt.conpty = true;
#endif
    m_vt.onReply = [this](const std::string& s) { m_pty.Write(s); };
    m_vt.onTitle = [this](const std::string& s) {
        if (onTitle) onTitle(wxString::FromUTF8(s));
    };
    m_vt.onClipboard = [](const std::string& s) {
        if (!wxTheClipboard->Open()) return;
        wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(s)));
        wxTheClipboard->Close();
    };
    m_vt.onBell = [this] {
        if (m_sinceBell.Time() < 1000) return;
        m_sinceBell.Start();
        wxBell();
    };
    m_pty.onData = [this](const char* data, size_t n) { Output(data, n); };
    m_pty.onExit = [this] { Ended("Sesi selesai"); };

    Bind(wxEVT_PAINT, &TermView::OnPaint, this);
    Bind(wxEVT_SIZE, &TermView::OnSize, this);
    Bind(wxEVT_SET_FOCUS, &TermView::OnFocus, this);
    Bind(wxEVT_KILL_FOCUS, &TermView::OnFocus, this);
    Bind(wxEVT_KEY_DOWN, &TermView::OnKeyDown, this);
    Bind(wxEVT_CHAR, &TermView::OnChar, this);
#ifdef __WXOSX__
    // Huruf yang ditahan berulang seperti di terminal lain; tanpa ini macOS menampilkan pilihan aksen.
    Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
        if (e.IsAutoRepeat() && e.GetUnicodeKey() == m_heldKey && !m_held.empty()) return Send(m_held);
        m_heldKey = e.GetUnicodeKey();
        m_held.clear();
        e.Skip();
    });
#endif
    Bind(wxEVT_MOUSEWHEEL, &TermView::OnWheel, this);
    Bind(wxEVT_CONTEXT_MENU, &TermView::OnContextMenu, this);
    Bind(wxEVT_TIMER, &TermView::OnTimer, this);
    for (auto t : {wxEVT_LEFT_DOWN, wxEVT_LEFT_UP, wxEVT_LEFT_DCLICK, wxEVT_MIDDLE_DOWN, wxEVT_MIDDLE_UP,
                   wxEVT_MIDDLE_DCLICK, wxEVT_MOTION})
        Bind(t, &TermView::OnMouse, this);
    Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { m_drag = Drag::None; });
    Bind(wxEVT_DPI_CHANGED, [this](wxDPIChangedEvent& e) {
        e.Skip();
        CallAfter([this] { ApplyTheme(); });
    });
    ApplyTheme();
}

// --- sesi -----------------------------------------------------------------------

void TermView::Run(const PtyCommand& c) {
    m_start.Stop();
    m_cmd = PtyCommand(c);
    m_typed = m_cmd.typed;
    m_vt.Write("\x1b" "c", 2);  // layar dan mode kembali ke awal
    m_sel = {};
    m_follow = true;
    m_pending = !m_fitted;  // tunggu ukuran jendela supaya program langsung mulai dengan lebar yang benar
    if (m_fitted) Begin();
    RepaintAll();
}

void TermView::Begin() {
    m_pending = false;
    m_sinceStart.Start();
    m_sinceOutput.Start();
    wxString err;
    if (!m_pty.Start(m_cmd, m_vt.Cols(), m_vt.Rows(), &err)) Ended(err);
    else if (!m_typed.empty()) m_start.Start(40);
}

// Perintah diketikkan setelah shell menampilkan prompt, jadi tidak tertelan oleh berkas konfigurasinya.
void TermView::TypeWhenReady() {
    const Pty::Input who = m_pty.Reading();
    const long quiet = m_sinceOutput.Time();
    if (who == Pty::Input::Editor ? m_vt.BracketedPaste() || quiet > 400 : who == Pty::Input::Line && quiet > 3000) {
        m_start.Stop();
        m_pty.Write(m_typed);
        m_typed.clear();
    } else if (m_sinceStart.Time() > 60000) {
        m_start.Stop();  // shell menjalankan program lain; ketik sendiri bila perlu
    }
}

void TermView::Ended(const wxString& why) {
    m_start.Stop();
    // Program yang mati mendadak tidak sempat mengembalikan layar dan mode mouse. 1049 hanya bila perlu:
    // kode itu juga memindahkan kursor ke posisi lama, jadi pesan ini akan menimpa keluaran.
    const std::string s = (m_vt.AltScreen() ? "\x1b[?1049l" : "") +
                          std::string("\x1b[?1000;1002;1003;1004;2004;2026;2031l\x1b[!p\r\n\x1b[2m[") + why.utf8_string() +
                          " — tekan Enter untuk memulai lagi]\x1b[0m";
    Output(s.data(), s.size());
    if (onTitle) onTitle(wxEmptyString);
}

void TermView::Output(const char* data, size_t n) {
    const bool holding = m_vt.Synchronizing();
    m_vt.Write(data, n);
    if (!holding && m_vt.Synchronizing()) m_syncing.Start();
    m_sinceOutput.Start();
    if (!m_flush.IsRunning()) m_flush.StartOnce(static_cast<int>(std::max(2L, kFrameMs - m_sinceFrame.Time())));
}

void TermView::Send(const std::string& bytes) {
    if (HasSelection()) Select({}, {});
    ScrollTo(m_vt.ScreenLine());
    m_pty.Write(bytes);
}

void TermView::Paste(const wxString& text) { Send(terminput::Paste(text.utf8_string(), m_vt.BracketedPaste())); }

wxString TermView::Text() const {
    return wxString::FromUTF8(TermText(m_vt, {{m_vt.FirstLine(), 0}, {m_vt.ScreenLine() + m_vt.Rows() - 1, m_vt.Cols()}}));
}

void TermView::OnTimer(wxTimerEvent& e) {
    if (&e.GetTimer() == &m_flush) Flush();
    else if (&e.GetTimer() == &m_resize) FitGrid();
    else if (&e.GetTimer() == &m_start) TypeWhenReady();
}

// --- ukuran & tema --------------------------------------------------------------

void TermView::ApplyTheme() {
    const Theme& t = theme::Current();
    VtScreen::Palette& p = m_vt.palette;
    const bool changed = p.dark != t.dark;
    std::copy(t.ansi, t.ansi + 16, p.ansi);
    p.fg = Rgb(t.text);
    p.bg = Rgb(t.bg);
    p.dark = t.dark;
    SetBackgroundColour(t.bg);
    Measure();
    if (m_fitted) FitGrid();
    if (changed && m_vt.SchemeEvents()) m_pty.Write(m_vt.SchemeReport());
    RepaintAll();
}

void TermView::Measure() {
    const wxFont base = theme::EditorFont();
    wxInfoDC dc(this);
    dc.SetFont(base);
    const wxFontMetrics fm = dc.GetFontMetrics();
    m_ascent = fm.ascent;
    m_cellH = std::max(1, fm.ascent + fm.descent);
    const wxString wide('M', 500), narrow('i', 500);
    const int width = dc.GetTextExtent(wide).x;
    m_cellW = std::max(1.0, width / 500.0);
    for (int i = 0; i < 4; ++i) {
        m_fonts[i] = base;
        if (i & 1) m_fonts[i].MakeBold();
        if (i & 2) m_fonts[i].MakeItalic();
        dc.SetFont(m_fonts[i]);
        m_even[i] = std::abs(dc.GetTextExtent(wide).x - width) <= 1 && std::abs(dc.GetTextExtent(narrow).x - width) <= 1;
    }
#ifdef __WXMSW__
    m_fallbacks.clear();
    m_fontFor.clear();
    for (const char* face : {"Segoe UI Symbol", "Microsoft YaHei", "Malgun Gothic", "Segoe UI Emoji"}) {
        wxFont f = base;
        if (!f.SetFaceName(face)) continue;
        dc.SetFont(f);
        m_fallbacks.push_back({f, dc.GetFontMetrics().ascent});
    }
#endif
    m_pad = FromDIP(4);
    m_bar = FromDIP(8);
    m_vt.cellW = wxRound(m_cellW);
    m_vt.cellH = m_cellH;
}

void TermView::FitGrid() {
    const wxSize s = GetClientSize();
    const int cols = static_cast<int>((s.x - m_pad - m_bar) / m_cellW), rows = (s.y - 2 * m_pad) / m_cellH;
    if (cols < 10 || rows < 2) return;  // panel belum ditata
    m_fitted = true;
    if (cols != m_vt.Cols() || rows != m_vt.Rows()) {
        m_vt.Resize(cols, rows);
        m_pty.Resize(cols, rows);
        m_sel = {};
        ScrollTo(Top());
        RepaintAll();
    }
    if (m_pending) Begin();
}

void TermView::OnSize(wxSizeEvent& e) {
    e.Skip();
    if (m_fitted) m_resize.StartOnce(100);  // program baru diberi tahu setelah selesai digeser
    else FitGrid();
    RepaintAll();
}

// --- menggambar -----------------------------------------------------------------

void TermView::Repaint(const wxRect& box) {
#ifdef __WXOSX__
    m_dirty.Union(box);
    if (!m_flush.IsRunning()) m_flush.StartOnce(1);
#else
    RefreshRect(box, false);
#endif
}

void TermView::RefreshLines(long long from, long long to) {
    const int a = static_cast<int>(std::max(0LL, from - Top())), b = static_cast<int>(std::min<long long>(m_vt.Rows() - 1, to - Top()));
    if (a <= b) Repaint(wxRect(0, Y(a), GetClientSize().x, (b - a + 1) * m_cellH));
}

void TermView::Flush() {
    if (m_vt.Synchronizing() && m_syncing.Time() < kSyncMs) {
        m_flush.StartOnce(4);
        return;
    }
    const wxSize size = GetClientSize();
    int top, bottom;
    if (m_vt.AltScreen() != m_wasAlt) {
        m_wasAlt = m_vt.AltScreen();
        m_sel = {};
        m_follow = true;
        RepaintAll();
    }
    if (!m_follow && m_top < m_vt.FirstLine()) {  // yang sedang dibaca sudah terbuang dari riwayat
        m_top = m_vt.FirstLine();
        RepaintAll();
    }
    if (m_vt.TakeDirty(&top, &bottom)) RefreshLines(m_vt.ScreenLine() + top, m_vt.ScreenLine() + bottom);
    if (Thumb() != m_thumb) Repaint(wxRect(size.x - m_bar, 0, m_bar, size.y));
    m_sinceFrame.Start();
#ifdef __WXOSX__
    m_flush.Stop();
    const double scale = GetContentScaleFactor();
    if (m_dirty.IsEmpty() || size.x <= 0 || size.y <= 0) return;
    if (!m_canvas.IsOk() || m_canvas.GetLogicalSize() != size || m_canvas.GetScaleFactor() != scale) {
        m_canvas.CreateWithLogicalSize(size, scale, 32);
        m_dirty = wxRect(size);
    }
    {
        wxMemoryDC dc(m_canvas);
        Paint(dc, m_dirty);
    }
    m_dirty = {};
    platform::ShowBitmap(this, m_canvas);
#endif
}

void TermView::OnPaint(wxPaintEvent&) {
    wxPaintDC dc(this);
    const wxRect box = GetUpdateRegion().GetBox();
    Paint(dc, box.IsEmpty() ? wxRect(GetClientSize()) : box);
}

void TermView::Paint(wxDC& dc, const wxRect& box) {
    const wxSize size = GetClientSize();
    const int rows = m_vt.Rows();
    const int first = std::max(0, (box.y - m_pad) / m_cellH), last = std::min(rows - 1, (box.GetBottom() - m_pad) / m_cellH);
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(Wx(m_vt.ReverseVideo() ? m_vt.palette.fg : m_vt.palette.bg));
    dc.DrawRectangle(0, 0, size.x, m_pad);
    if (Y(rows) < size.y) dc.DrawRectangle(0, Y(rows), size.x, size.y - Y(rows));
#ifdef __WXMSW__
    // Lewat bitmap setinggi satu baris: tanpa kedip dan tanpa buffer seukuran jendela.
    if (size.x <= 0) return;
    wxBitmap line(size.x, m_cellH, dc);
    wxMemoryDC mem(line);
    for (int y = first; y <= last; ++y) {
        DrawRow(mem, y, 0);
        dc.Blit(0, Y(y), size.x, m_cellH, &mem, 0, 0);
    }
#else
    for (int y = first; y <= last; ++y) DrawRow(dc, y, Y(y));
#endif
    m_thumb = Thumb();
    if (!m_thumb.IsEmpty()) {
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(theme::Current().guide);
        dc.DrawRectangle(m_thumb);
    }
}

wxRect TermView::Thumb() const {
    const double history = static_cast<double>(m_vt.HistorySize());
    if (history <= 0) return {};
    const wxSize s = GetClientSize();
    const int h = std::max(FromDIP(24), static_cast<int>(s.y * m_vt.Rows() / (history + m_vt.Rows())));
    const int y = static_cast<int>((s.y - h) * (static_cast<double>(Top() - m_vt.FirstLine()) / history));
    return {s.x - m_bar + m_bar / 4, y, m_bar / 2, h};
}

void TermView::DrawRow(wxDC& dc, int y, int top) {
    const long long line = Top() + y;
    const VtScreen::Row& r = m_vt.Line(line, &m_scratch);
    const int cols = m_vt.Cols();
    uint32_t fg0 = m_vt.palette.fg, bg0 = m_vt.palette.bg;
    if (m_vt.ReverseVideo()) std::swap(fg0, bg0);
    const wxRect whole(0, top, GetClientSize().x, m_cellH);
    wxDCClipper clip(dc, whole);  // huruf yang menjorok tidak meninggalkan bekas di baris lain
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(Wx(bg0));
    dc.DrawRectangle(whole);

    const auto selected = [&](int x) { return !(TermPos{line, x} < m_sel.from) && TermPos{line, x} < m_sel.to; };
    for (int x = 0; x < cols;) {
        const VtScreen::Style& st = r.cells[x].style;
        const bool sel = selected(x);
        int end = x + 1;
        while (end < cols && SameLook(r.cells[end].style, st) && selected(end) == sel) ++end;
        uint32_t fg = m_vt.Rgb(st.fg, fg0), bg = m_vt.Rgb(st.bg, bg0);
        if (st.flags & VtScreen::kInverse) std::swap(fg, bg);
        if (sel) bg = Rgb(theme::Current().selection);
        if (bg != bg0) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(Wx(bg));
            dc.DrawRectangle(X(x), top, X(end) - X(x), m_cellH);
        }
        DrawCells(dc, r, x, end, top, fg, bg);
        x = end;
    }

    if (line != m_vt.ScreenLine() + m_vt.CursorY() || !m_vt.CursorVisible() || !m_pty.Running()) return;
    const int x = m_vt.CursorX(), end = x + (r.cells[x].style.flags & VtScreen::kWide ? 2 : 1);
    wxRect box(X(x), top, X(end) - X(x), m_cellH);
    const uint32_t caret = Rgb(theme::Current().caret);
    if (!HasFocus()) {
        dc.SetPen(Wx(caret));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(box);
        return;
    }
    if (m_vt.Shape() == VtScreen::CursorShape::Bar) box.width = FromDIP(2);
    if (m_vt.Shape() == VtScreen::CursorShape::Underline) box = {box.x, box.GetBottom() + 1 - FromDIP(2), box.width, FromDIP(2)};
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(Wx(caret));
    dc.DrawRectangle(box);
    if (m_vt.Shape() == VtScreen::CursorShape::Block) DrawCells(dc, r, x, end, top, bg0, caret);
}

void TermView::DrawCells(wxDC& dc, const VtScreen::Row& r, int from, int to, int top, uint32_t fg, uint32_t bg) {
    const VtScreen::Style& st = r.cells[from].style;
    if (st.flags & VtScreen::kHidden) return;
    const auto shade = [&](uint32_t c) { return st.flags & VtScreen::kDim ? Blend(c, bg, 110) : c; };
    const wxColour ink = Wx(shade(Readable(fg, bg)));
    const int font = (st.flags & VtScreen::kBold ? 1 : 0) | (st.flags & VtScreen::kItalic ? 2 : 0);
    dc.SetFont(m_fonts[font]);
    dc.SetTextForeground(ink);
    wxString run;
    int start = 0;
    const auto flush = [&] {
        if (!run.Trim().empty()) dc.DrawText(run, X(start), top);
        run.clear();
    };
    for (int x = from; x < to; ++x) {
        const VtScreen::Cell& c = r.cells[x];
        if (!c.ch || c.ch == ' ') {
            if (!run.empty()) run += ' ';
        } else if (c.ch < 0x7F && !c.extra && m_even[font]) {
            if (run.empty()) start = x;
            run += static_cast<char>(c.ch);
        } else {
            flush();
            const int cells = c.style.flags & VtScreen::kWide ? 2 : 1;
            if (DrawGraphic(dc, c.ch, wxRect(X(x), top, X(x + cells) - X(x), m_cellH), shade(fg), bg)) continue;
            const wxString s = wxString::FromUTF8(VtScreen::Utf8(r.Text(x)));
            int y = top;
#ifdef __WXMSW__
            const size_t other = FontFor(dc, c.ch);
            dc.SetFont(other ? m_fallbacks[other - 1].font : m_fonts[font]);
            if (other) y += m_ascent - m_fallbacks[other - 1].ascent;
#elif defined(__WXGTK__)
            // Pango memakai tinggi font pengganti: samakan garis dasarnya dengan huruf lain di baris ini.
            int w, h, descent;
            dc.GetTextExtent(s, &w, &h, &descent);
            y += m_ascent - (h - descent);
#endif
            dc.DrawText(s, X(x), y);
#ifdef __WXMSW__
            dc.SetFont(m_fonts[font]);
#endif
        }
    }
    flush();
    const int thin = FromDIP(1);
    dc.SetPen(*wxTRANSPARENT_PEN);
    if (st.flags & VtScreen::kUnderline || st.link) {
        dc.SetBrush(st.flags & VtScreen::kUnderline ? ink : Wx(Blend(fg, bg, 128)));
        dc.DrawRectangle(X(from), top + std::min(m_ascent + thin, m_cellH - thin), X(to) - X(from), thin);
    }
    if (st.flags & VtScreen::kStrike) {
        dc.SetBrush(ink);
        dc.DrawRectangle(X(from), top + m_ascent * 2 / 3, X(to) - X(from), thin);
    }
}

#ifdef __WXMSW__
size_t TermView::FontFor(wxDC& dc, char32_t c) {
    const auto known = m_fontFor.find(c);
    if (known != m_fontFor.end()) return known->second;
    size_t n = 0;
    if (c > 0xFFFF) {
        n = c >= 0x1F000 && c < 0x20000 ? m_fallbacks.size() : 0;  // emoji: yang terakhir
    } else if (dc.SetFont(m_fonts[0]); !platform::FontHas(dc, c)) {
        for (size_t i = 0; i < m_fallbacks.size() && !n; ++i)
            if (dc.SetFont(m_fallbacks[i].font); platform::FontHas(dc, c)) n = i + 1;
    }
    return m_fontFor[c] = n;
}
#endif

// Garis kotak dan blok digambar sendiri supaya bersambung tanpa celah antar sel di font apa pun.
bool TermView::DrawGraphic(wxDC& dc, char32_t c, const wxRect& box, uint32_t ink, uint32_t bg) {
    if (c < 0x2500 || c > 0x259F) return false;
    const int w = box.width, h = box.height;
    const auto fill = [&](int x0, int y0, int x1, int y1) {
        if (x0 < x1 && y0 < y1) dc.DrawRectangle(box.x + x0, box.y + y0, x1 - x0, y1 - y0);
    };
    if (c >= 0x2580) {
        const int n = static_cast<int>(c) - 0x2580, midX = w - (w * 4 + 4) / 8, midY = h - (h * 4 + 4) / 8;
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(Wx(n >= 17 && n <= 19 ? Blend(bg, ink, static_cast<uint32_t>(n - 16) * 64) : ink));
        if (n == 0) fill(0, 0, w, midY);                             // ▀
        else if (n <= 8) fill(0, h - (h * n + 4) / 8, w, h);         // ▁▂▃▄▅▆▇█
        else if (n <= 15) fill(0, 0, (w * (16 - n) + 4) / 8, h);     // ▉▊▋▌▍▎▏
        else if (n == 16) fill((w * 4 + 4) / 8, 0, w, h);            // ▐
        else if (n <= 19) fill(0, 0, w, h);                          // ░▒▓
        else if (n == 20) fill(0, 0, w, std::max(1, h / 8));         // ▔
        else if (n == 21) fill(w - std::max(1, w / 8), 0, w, h);     // ▕
        else {                                                       // ▖▗▘▙▚▛▜▝▞▟: kiri-atas 1, kanan-atas 2, bawah 4 dan 8
            static const int kQuadrants[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14};
            const int q = kQuadrants[n - 22], left = w - midX;
            if (q & 1) fill(0, 0, left, midY);
            if (q & 2) fill(left, 0, w, midY);
            if (q & 4) fill(0, midY, left, h);
            if (q & 8) fill(left, midY, w, h);
        }
        return true;
    }
    const int arms = kBox[c - 0x2500];
    if (!arms) return false;
    const int thin = std::max(1, wxRound(m_cellH / 16.0));
    const int up = (arms >> 12) * thin, right = (arms >> 8 & 15) * thin, down = (arms >> 4 & 15) * thin, left = (arms & 15) * thin;
    if (c >= 0x256D && c <= 0x2570) {  // sudut bulat ╭╮╯╰
        const double cx = (w - thin) / 2 + thin / 2.0, cy = (h - thin) / 2 + thin / 2.0, radius = std::min(w, h) / 2.0;
        const double endX = right ? w : 0, endY = down ? h : 0, sx = right ? 1 : -1, sy = down ? 1 : -1;
        if (wxGraphicsContext* gc = dc.GetGraphicsContext()) {
            wxGraphicsPath path = gc->CreatePath();
            path.MoveToPoint(box.x + cx, box.y + endY);
            path.AddLineToPoint(box.x + cx, box.y + cy + sy * radius);
            path.AddQuadCurveToPoint(box.x + cx, box.y + cy, box.x + cx + sx * radius, box.y + cy);
            path.AddLineToPoint(box.x + endX, box.y + cy);
            gc->SetPen(wxPen(Wx(ink), thin));
            gc->StrokePath(path);
            return true;
        }
    }
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(Wx(ink));
    const int across = std::max(left, right), along = std::max(up, down);  // tebal garis datar dan garis tegak
    const int gap = c >= 0x256D && c <= 0x2570 ? thin * 2 : 0;             // tanpa grafik halus: sudutnya dipotong
    const int x0 = (w - along) / 2, y0 = (h - across) / 2;
    if (up) fill((w - up) / 2, 0, (w - up) / 2 + up, gap ? y0 - gap + thin : y0 + across);
    if (down) fill((w - down) / 2, y0 + gap, (w - down) / 2 + down, h);
    if (left) fill(0, (h - left) / 2, gap ? x0 - gap + thin : x0 + along, (h - left) / 2 + left);
    if (right) fill(x0 + gap, (h - right) / 2, w, (h - right) / 2 + right);
    if (gap) fill(x0 + (right ? thin : -thin), y0 + (down ? thin : -thin), x0 + (right ? 2 : 0) * thin, y0 + (down ? 2 : 0) * thin);
    return true;
}

// --- papan ketik ----------------------------------------------------------------

std::string TermView::Encode(const wxKeyEvent& e) const {
    using terminput::Key;
    const terminput::Mods mods{e.ShiftDown(), e.AltDown(), e.RawControlDown()};
    const int code = e.GetKeyCode();
    Key k = Key::None;
    switch (code) {
        case WXK_UP: case WXK_NUMPAD_UP: k = Key::Up; break;
        case WXK_DOWN: case WXK_NUMPAD_DOWN: k = Key::Down; break;
        case WXK_RIGHT: case WXK_NUMPAD_RIGHT: k = Key::Right; break;
        case WXK_LEFT: case WXK_NUMPAD_LEFT: k = Key::Left; break;
        case WXK_HOME: case WXK_NUMPAD_HOME: k = Key::Home; break;
        case WXK_END: case WXK_NUMPAD_END: k = Key::End; break;
        case WXK_INSERT: case WXK_NUMPAD_INSERT: k = Key::Insert; break;
        case WXK_DELETE: case WXK_NUMPAD_DELETE: k = Key::Delete; break;
        case WXK_PAGEUP: case WXK_NUMPAD_PAGEUP: k = Key::PageUp; break;
        case WXK_PAGEDOWN: case WXK_NUMPAD_PAGEDOWN: k = Key::PageDown; break;
        case WXK_RETURN: case WXK_NUMPAD_ENTER: k = Key::Enter; break;
        case WXK_TAB: k = Key::Tab; break;
        case WXK_BACK: k = Key::Backspace; break;
        case WXK_ESCAPE: k = Key::Escape; break;
        default:
            if (code >= WXK_F1 && code <= WXK_F12) k = static_cast<Key>(static_cast<int>(Key::F1) + code - WXK_F1);
            break;
    }
#ifdef __WXOSX__
    if (e.CmdDown())  // seperti di iTerm2 dan VS Code: awal baris, akhir baris, hapus baris
        return k == Key::Left ? "\x01" : k == Key::Right ? "\x05" : k == Key::Backspace ? "\x15" : "";
    if (mods.alt && !mods.ctrl && (k == Key::Left || k == Key::Right)) return k == Key::Left ? "\x1b" "b" : "\x1b" "f";
#else
    if (code == WXK_F4 && mods.alt) return {};  // tutup jendela
#endif
    if (k != Key::None) return terminput::Encode(k, mods, m_vt.AppCursorKeys());
#ifndef __WXOSX__
    if (mods.alt) return {};  // AltGr dan Alt+huruf: karakternya datang lewat wxEVT_CHAR
#endif
    return mods.ctrl && code >= 32 && code < 127 ? terminput::Ctrl(static_cast<char>(code), mods.shift, mods.alt) : std::string();
}

// Tombol yang dipakai program terminal tidak boleh dicuri menu. Yang tetap milik turboIDE: Cmd (macOS), kombinasi
// Ctrl+Shift / Ctrl+Alt, tombol F, serta Ctrl+Tab dan Ctrl+PgUp/PgDn untuk pindah tab.
bool TermView::ClaimsKeyBeforeAccelerator(const wxKeyEvent& e, int) const {
    const int k = e.GetKeyCode();
    if (!m_pty.Running() || (k >= WXK_F1 && k <= WXK_F24)) return false;
    if (e.RawControlDown() && (e.ShiftDown() || e.AltDown() || k == WXK_TAB || k == WXK_PAGEUP || k == WXK_PAGEDOWN)) return false;
#ifdef __WXOSX__
    if (e.CmdDown()) return false;
    if (!e.RawControlDown() && e.GetUnicodeKey() >= 32) return true;  // huruf biasa: tidak perlu ditanyakan ke menu
#endif
    return !Encode(e).empty();
}

void TermView::OnKeyDown(wxKeyEvent& e) {
    const int k = e.GetKeyCode();
    if (!m_pty.Running()) {
        if (k == WXK_RETURN || k == WXK_NUMPAD_ENTER) Restart();
        else e.Skip();
        return;
    }
#ifndef __WXOSX__
    const bool ctrl = e.ControlDown() && !e.AltDown(), shift = e.ShiftDown();
    if ((ctrl && shift && k == 'C') || (ctrl && k == WXK_INSERT) || (ctrl && !shift && k == 'C' && HasSelection()))
        return Edit(wxID_COPY);
    if ((ctrl && shift && k == 'V') || (!ctrl && shift && k == WXK_INSERT)) return Edit(wxID_PASTE);
#ifdef __WXMSW__
    if (ctrl && k == 'V') return Edit(wxID_PASTE);  // seperti di Windows Terminal
#endif
#endif
    if (e.ShiftDown() && !m_vt.AltScreen() && (k == WXK_PAGEUP || k == WXK_PAGEDOWN)) {
        ScrollTo(Top() + (k == WXK_PAGEUP ? 1 - m_vt.Rows() : m_vt.Rows() - 1));
        return;
    }
    const std::string s = Encode(e);
    if (s.empty()) e.Skip();
    else Send(s);
}

void TermView::OnChar(wxKeyEvent& e) {
    const uint32_t c = e.GetUnicodeChar().GetValue();  // GetUnicodeKey() di Windows tidak memuat emoji
    bool control = e.RawControlDown();
    std::string prefix;
#ifdef __WXOSX__
    control |= e.CmdDown();
#else
    if (e.AltDown() && control) control = false;  // AltGr
    else if (e.AltDown()) prefix = "\x1b";
#endif
    if (c < 32 || c == 127 || control || !m_pty.Running()) return e.Skip();
    const std::string s = prefix + VtScreen::Utf8(std::u32string(1, c));
#ifdef __WXOSX__
    if (wxToupper(e.GetUnicodeKey()) == m_heldKey) m_held = s;  // bukan hasil IME atau tombol aksen
#endif
    Send(s);
}

void TermView::OnFocus(wxFocusEvent& e) {
    e.Skip();
    RefreshLines(m_vt.ScreenLine() + m_vt.CursorY(), m_vt.ScreenLine() + m_vt.CursorY());
    if (m_vt.FocusEvents()) m_pty.Write(e.GetEventType() == wxEVT_SET_FOCUS ? "\x1b[I" : "\x1b[O");
}

// --- mouse, seleksi, clipboard --------------------------------------------------

void TermView::ScrollTo(long long top) {
    top = std::max(m_vt.FirstLine(), std::min(top, m_vt.ScreenLine()));
    if (top != (m_follow ? m_vt.ScreenLine() : m_top)) RepaintAll();
    m_follow = top == m_vt.ScreenLine();
    m_top = top;
}

TermPos TermView::CellAt(const wxPoint& p) const {
    const int col = static_cast<int>((p.x - m_pad) / m_cellW), row = (p.y - m_pad) / m_cellH;
    return {Top() + std::max(0, std::min(row, m_vt.Rows() - 1)), std::max(0, std::min(col, m_vt.Cols() - 1))};
}

TermPos TermView::EdgeAt(const wxPoint& p) const {
    if (p.y < m_pad) return {Top(), 0};
    if (p.y >= Y(m_vt.Rows())) return {Top() + m_vt.Rows() - 1, m_vt.Cols()};
    const int col = static_cast<int>((p.x - m_pad) / m_cellW + 0.5);
    return {CellAt(p).line, std::max(0, std::min(col, m_vt.Cols()))};
}

// Program yang meminta mouse (claude layar penuh, vim, htop) menerimanya. Shift — di macOS juga Option — memaksa
// seleksi biasa, seperti di aplikasi terminal lain.
bool TermView::MouseToProgram(const wxMouseEvent& e) const {
#ifdef __WXOSX__
    if (e.AltDown()) return false;
#endif
    return m_vt.MouseMode() != VtScreen::Mouse::Off && m_follow && !e.ShiftDown() && m_pty.Running();
}

void TermView::ReportMouse(int button, bool press, const TermPos& at, const wxMouseEvent& e) {
    m_pty.Write(terminput::Mouse(button, press, at.col, static_cast<int>(at.line - m_vt.ScreenLine()),
                                 {e.ShiftDown(), e.AltDown(), e.RawControlDown()}, m_vt.MouseSgr()));
}

void TermView::Release() {
    m_drag = Drag::None;
    if (HasCapture()) ReleaseMouse();
}

void TermView::Select(TermPos a, TermPos b) {
    if (b < a) std::swap(a, b);
    const TermRange old = m_sel;
    m_sel = {a, b};
    if (!(old.from == old.to)) RefreshLines(old.from.line, old.to.line);
    if (HasSelection()) RefreshLines(a.line, b.line);
}

void TermView::OnMouse(wxMouseEvent& e) {
    const wxPoint p = e.GetPosition();
    const TermPos at = CellAt(p);
    const bool middle = e.MiddleDown() || e.MiddleDClick() || e.MiddleUp();
    const bool down = e.LeftDown() || e.LeftDClick() || e.MiddleDown() || e.MiddleDClick();
    const bool moved = !(at == m_mouseCell);
    m_mouseCell = at;
    if (down) {
        SetFocus();
        if (HasCapture()) Release();
    }

    if (m_drag != Drag::None) {  // lanjutan dari tombol yang sudah ditekan
        if (m_drag == Drag::Scrollbar) {
            const int room = std::max(1, GetClientSize().y - m_thumb.height);
            ScrollTo(m_vt.FirstLine() + static_cast<long long>(m_vt.HistorySize()) * std::max(0, p.y - m_thumb.height / 2) / room);
        } else if (m_drag == Drag::Program) {
            if (!e.ButtonUp() && moved && m_vt.MouseMode() != VtScreen::Mouse::Click) ReportMouse(32 + m_button, true, at, e);
            if (e.ButtonUp()) ReportMouse(m_button, false, at, e);
        } else {
            if (p.y < 0) ScrollTo(Top() - 1);
            else if (p.y > GetClientSize().y) ScrollTo(Top() + 1);
            Select(m_anchor, EdgeAt(p));
        }
        if (e.ButtonUp()) {
            if (m_drag == Drag::Select) CopySelection(true);
            Release();
        }
        return;
    }

    if (e.LeftDown() && e.CmdDown()) {
        const std::string link = TermLinkAt(m_vt, at);
        if (!link.empty() && onLink) return onLink(wxString::FromUTF8(link));
    }
    if (e.LeftDown() && p.x >= GetClientSize().x - m_bar && !m_thumb.IsEmpty()) {
        m_drag = Drag::Scrollbar;
        CaptureMouse();
    } else if (MouseToProgram(e)) {
        if (down) {
            m_button = middle ? 1 : 0;
            m_drag = Drag::Program;
            CaptureMouse();
            ReportMouse(m_button, true, at, e);
        } else if (moved && m_vt.MouseMode() == VtScreen::Mouse::Motion) {
            ReportMouse(35, true, at, e);
        }
    } else if (middle && down) {
#ifdef __WXGTK__
        PasteClipboard(true);
#endif
    } else if (e.LeftDClick()) {
        m_doubleClick = wxGetLocalTimeMillis();
        const TermRange word = TermWordAt(m_vt, at);
        Select(word.from, word.to);
        CopySelection(true);
    } else if (e.LeftDown() && wxGetLocalTimeMillis() - m_doubleClick < 400) {  // klik ketiga
        const TermRange line = TermLineAt(m_vt, at);
        Select(line.from, line.to);
        CopySelection(true);
    } else if (e.LeftDown()) {
        if (!e.ShiftDown() || !HasSelection()) {
            m_anchor = EdgeAt(p);
            Select(m_anchor, m_anchor);
        } else {
            Select(m_anchor, EdgeAt(p));
        }
        m_drag = Drag::Select;
        CaptureMouse();
    }
    if (e.Moving()) {
        const bool link = e.CmdDown() && !TermLinkAt(m_vt, at).empty();
        SetCursor(wxCursor(link ? wxCURSOR_HAND : MouseToProgram(e) ? wxCURSOR_ARROW : wxCURSOR_IBEAM));
    }
}

void TermView::OnWheel(wxMouseEvent& e) {
    if (e.GetWheelAxis() != wxMOUSE_WHEEL_VERTICAL) return e.Skip();
    const int delta = std::max(1, e.GetWheelDelta());
    m_wheel += e.GetWheelRotation() * std::max(1, e.GetLinesPerAction());
    const int lines = m_wheel / delta;
    m_wheel -= lines * delta;
    if (!lines) return;
    const bool program = MouseToProgram(e);
    if (!program && !m_vt.AltScreen()) return ScrollTo(Top() - lines);
    if (!program && !m_vt.AltScroll()) return;
    for (int i = 0; i < std::min(std::abs(lines), 50); ++i) {
        if (program) ReportMouse(lines > 0 ? 64 : 65, true, CellAt(e.GetPosition()), e);
        else m_pty.Write(terminput::Encode(lines > 0 ? terminput::Key::Up : terminput::Key::Down, {}, m_vt.AppCursorKeys()));
    }
}

void TermView::CopySelection(bool primary) {
#ifndef __WXGTK__
    if (primary) return;  // seleksi utama (tempel dengan klik tengah) hanya ada di X11 / Wayland
#endif
    const std::string text = TermText(m_vt, m_sel);
    if (text.empty() || !wxTheClipboard->Open()) return;
    wxTheClipboard->UsePrimarySelection(primary);
    wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(text)));
    wxTheClipboard->UsePrimarySelection(false);
    wxTheClipboard->Close();
}

void TermView::PasteClipboard(bool primary) {
    if (!m_pty.Running() || !wxTheClipboard->Open()) return;
    wxTheClipboard->UsePrimarySelection(primary);
    wxFileDataObject files;
    wxTextDataObject text;
    wxString s;
    if (wxTheClipboard->IsSupported(wxDF_FILENAME) && wxTheClipboard->GetData(files)) s = QuotePaths(files.GetFilenames());
    else if (wxTheClipboard->IsSupported(wxDF_UNICODETEXT) && wxTheClipboard->GetData(text)) s = text.GetText();
    const bool image = s.empty() && wxTheClipboard->IsSupported(wxDF_BITMAP);
    wxTheClipboard->UsePrimarySelection(false);
    wxTheClipboard->Close();
    if (!s.empty()) Paste(s);
#ifdef __WXMSW__
    else if (image) Send("\x1bv");  // claude mengambil gambar dari clipboard sendiri: Alt+V di Windows, Ctrl+V di lainnya
#else
    else if (image) Send("\x16");
#endif
}

void TermView::Edit(int id) {
    if (id == wxID_COPY) CopySelection(false);
    if (id == wxID_PASTE) PasteClipboard(false);
    if (id == wxID_SELECTALL) Select({m_vt.FirstLine(), 0}, {m_vt.ScreenLine() + m_vt.Rows() - 1, m_vt.Cols()});
}

void TermView::OnContextMenu(wxContextMenuEvent&) {
    wxMenu m;
#ifdef __WXGTK__  // Ctrl+C dan Ctrl+V saja milik program di dalam terminal
    m.Append(wxID_COPY, "Salin\tCtrl+Shift+C");
    m.Append(wxID_PASTE, "Tempel\tCtrl+Shift+V");
#else
    m.Append(wxID_COPY, "Salin");
    m.Append(wxID_PASTE, "Tempel");
#endif
    m.Append(wxID_SELECTALL, "Pilih semua");
    m.AppendSeparator();
    m.Append(wxID_REFRESH, "Mulai ulang sesi");
    m.Enable(wxID_COPY, HasSelection());
    m.Enable(wxID_PASTE, m_pty.Running());
    const int id = GetPopupMenuSelectionFromUser(m);
    if (id != wxID_REFRESH) return Edit(id);
    if (!Busy() || wxMessageBox("Program di terminal ini masih berjalan. Hentikan dan mulai ulang?", "turboIDE",
                                wxYES_NO | wxICON_QUESTION, this) == wxYES)
        Restart();
}
