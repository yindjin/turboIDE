#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

// Emulator terminal (VT/xterm) tanpa GUI: menerima byte keluaran program dan menyimpan isi layarnya.
// Dipakai TermView supaya CLI agent AI berjalan persis seperti di aplikasi terminal.
class VtScreen {
public:
    // Warna: 0 = bawaan tema, kPalette | 0..255, atau kRgb | 0xRRGGBB.
    using Color = uint32_t;
    static constexpr Color kPalette = 1u << 24, kRgb = 2u << 24;

    enum Flag : uint16_t {
        kBold = 1, kDim = 2, kItalic = 4, kUnderline = 8, kInverse = 16, kHidden = 32, kStrike = 64,
        kWide = 128,  // karakter dua kolom; sel di kanannya bertanda kTail
        kTail = 256,
    };
    struct Style {
        Color fg = 0, bg = 0;
        uint16_t flags = 0;
        uint16_t link = 0;  // > 0: tautan OSC 8, lihat Link()
        bool operator==(const Style& o) const { return fg == o.fg && bg == o.bg && flags == o.flags && link == o.link; }
    };
    struct Cell {
        char32_t ch = 0;     // 0 = kosong
        uint16_t extra = 0;  // > 0: lanjutan karakter gabungan (aksen, emoji) di Row::extra[extra - 1]
        Style style;
    };
    struct Row {
        std::vector<Cell> cells;
        std::vector<std::u32string> extra;
        bool wrapped = false;  // teksnya bersambung ke baris berikutnya
        std::u32string Text(int col) const;  // karakter lengkap di satu sel ("" = kosong)
    };

    enum class Mouse { Off, Click, Drag, Motion };
    enum class CursorShape { Block, Underline, Bar };

    VtScreen(int cols, int rows);

    void Write(const char* data, size_t n);
    void Resize(int cols, int rows);

    int Cols() const { return m_cols; }
    int Rows() const { return m_rows; }

    // Baris bernomor tetap: 0 = baris pertama sejak awal sesi. Selnya bisa lebih banyak daripada Cols(). Yang masih tersimpan: FirstLine() sampai
    // ScreenLine() + Rows() - 1; layar yang tampil dimulai di ScreenLine().
    long long FirstLine() const { return m_dropped; }
    long long ScreenLine() const { return m_dropped + static_cast<long long>(HistorySize()); }
    size_t HistorySize() const { return m_alt ? 0 : m_history.size(); }
    const Row& Line(long long line, Row* scratch) const;
    const std::string& Link(uint16_t id) const;
    static std::string Utf8(const std::u32string& s);

    // Kursor (posisi di layar).
    int CursorX() const { return m_cur.x; }
    int CursorY() const { return m_cur.y; }
    bool CursorVisible() const { return m_cursorVisible; }
    CursorShape Shape() const { return m_shape; }

    // Mode yang diminta program; menentukan cara tombol, mouse, dan tempel dikirim.
    bool AppCursorKeys() const { return m_appCursor; }
    bool BracketedPaste() const { return m_bracketedPaste; }
    bool FocusEvents() const { return m_focusEvents; }
    bool SchemeEvents() const { return m_schemeEvents; }
    bool AltScreen() const { return m_alt; }
    bool AltScroll() const { return m_altScroll; }
    bool ReverseVideo() const { return m_reverseVideo; }
    Mouse MouseMode() const { return m_mouse; }
    bool MouseSgr() const { return m_mouseSgr; }
    bool Synchronizing() const { return m_sync; }  // program sedang menggambar: tunda menampilkan
    void EndSync() { m_sync = false; }

    // Baris layar yang berubah sejak panggilan terakhir; false = tidak ada.
    bool TakeDirty(int* top, int* bottom);

    // Warna tema (0xRRGGBB), juga untuk menjawab pertanyaan warna dari program.
    struct Palette {
        uint32_t ansi[16] = {}, fg = 0xFFFFFF, bg = 0;
        bool dark = true;
    };
    Palette palette;
    uint32_t Rgb(Color c, uint32_t def) const;
    std::string SchemeReport() const;  // laporan tema gelap/terang (mode 2031)

    int cellW = 8, cellH = 16;           // piksel per sel
    bool conpty = false;                 // Windows: ConPTY menggambar ulang sendiri setelah resize
    std::string program = "turboIDE";    // nama & versi untuk XTVERSION

    std::function<void(const std::string&)> onReply;      // jawaban untuk program
    std::function<void(const std::string&)> onTitle;      // judul (UTF-8)
    std::function<void(const std::string&)> onClipboard;  // program menyalin teks (UTF-8)
    std::function<void()> onBell;

private:
    struct Cursor {
        int x = 0, y = 0;
        bool wrap = false;  // kolom terakhir sudah terisi: karakter berikutnya pindah baris
        bool origin = false;
        Style style;
        char charset[2] = {'B', 'B'};
        int gl = 0;
    };
    // Riwayat disimpan ringkas: teks UTF-8 + deretan gaya (±10x lebih kecil daripada sel).
    struct Run {
        uint16_t count;
        Style style;
    };
    struct PackedLine {
        std::string text;
        std::vector<Run> runs;
        bool wrapped = false;
    };
    enum class State { Ground, Escape, EscapeInter, Csi, Str, StrEscape };

    // Parser
    void Decode(unsigned char b);
    void Input(char32_t c);
    void Control(char32_t c);
    void Escape(char32_t c);
    void Csi(char final);
    void CsiPrivate(char final);
    void Sgr();
    void ParseParams();
    int Param(size_t i, int def) const;
    void SetMode(int mode, bool on);
    int ModeState(int mode) const;
    void FinishString();
    void Osc(const std::string& s);
    void Reply(const std::string& s) const {
        if (onReply) onReply(s);
    }

    // Isi layar
    void Print(char32_t c);
    bool Join(char32_t c, int width);
    void MoveTo(int x, int y);
    void LineFeed();
    void ReverseIndex();
    void Scroll(int top, int bottom, int lines, bool keep);  // lines > 0 naik, < 0 turun
    void EraseCells(int y, int from, int to);
    void EraseDisplay(int how);
    void InsertCells(int n);
    void DeleteCells(int n);
    static void Trim(Row& r, int cols);
    Row& Edit(int y);
    void Split(Row& r, int x);
    void SwitchScreen(bool alt);
    void SaveCursor() { m_saved[m_alt] = m_cur; }
    void RestoreCursor();
    void Reset();
    void ResetTabs();
    Row BlankRow() const;
    Cell BlankCell() const;
    void PushHistory(const Row& r);
    static PackedLine Pack(const Row& r);
    static void Unpack(const PackedLine& p, int cols, Row* out);
    uint16_t AddLink(const std::string& url);
    void Dirty(int y) { Dirty(y, y); }
    void Dirty(int top, int bottom);
    Row& Cur() { return m_screen[m_cur.y]; }

    int m_cols, m_rows;
    std::vector<Row> m_screen, m_other;  // layar aktif & yang tersembunyi (utama/alternatif)
    std::deque<PackedLine> m_history;
    long long m_dropped = 0;  // baris riwayat tertua yang sudah dibuang
    Cursor m_cur, m_saved[2];
    int m_top = 0, m_bottom = 0;  // daerah gulir
    int m_otherTop = 0, m_otherBottom = 0;
    std::vector<bool> m_tabs;
    char32_t m_last = 0;  // karakter terakhir, untuk REP
    std::vector<std::string> m_links;

    bool m_alt = false, m_autowrap = true, m_insert = false, m_newline = false, m_cursorVisible = true;
    bool m_appCursor = false, m_bracketedPaste = false, m_focusEvents = false, m_schemeEvents = false;
    bool m_altScroll = true, m_reverseVideo = false, m_mouseSgr = false, m_sync = false;
    Mouse m_mouse = Mouse::Off;
    CursorShape m_shape = CursorShape::Block;

    State m_state = State::Ground;
    char32_t m_cp = 0, m_cpMin = 0;  // karakter UTF-8 yang belum lengkap
    int m_cpLeft = 0;
    char m_strKind = 0;  // ']' OSC, selain itu diabaikan
    std::string m_seq;   // parameter CSI / perantara ESC / isi string
    std::vector<int> m_params;       // -1 = kosong
    std::vector<bool> m_sub;         // dipisah ':' dari parameter sebelumnya
    std::string m_inter;             // byte perantara CSI

    int m_dirtyTop = 0, m_dirtyBottom = -1;
};
