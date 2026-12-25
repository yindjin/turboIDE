#pragma once
#include <string>

// Tombol, mouse, dan tempelan → byte yang dikirim terminal ke program (konvensi xterm).
namespace terminput {

enum class Key {
    None, Up, Down, Right, Left, Home, End, Insert, Delete, PageUp, PageDown, Enter, Tab, Backspace, Escape,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
};
struct Mods {
    bool shift = false, alt = false, ctrl = false;
};

std::string Encode(Key k, Mods m, bool appCursor);
std::string Ctrl(char c, bool shift, bool alt);  // Ctrl + tombol karakter; "" = tidak ada padanannya

// Kode tombol mouse: 0 kiri, 1 tengah, 2 kanan, 3 tidak ada, 64 gulir naik, 65 gulir turun; +32 untuk gerakan.
std::string Mouse(int button, bool press, int col, int row, Mods m, bool sgr);

std::string Paste(const std::string& utf8, bool bracketed);

}  // namespace terminput
