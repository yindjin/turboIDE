#include "term/TermInput.h"

namespace terminput {

std::string Encode(Key k, Mods m, bool appCursor) {
    const std::string alt = m.alt ? "\x1b" : "";
    switch (k) {
        case Key::None: return {};
        // Terminal biasa tidak bisa membedakan Shift+Enter; ESC CR dibaca claude, gemini, dan codex sebagai baris baru.
        case Key::Enter: return m.shift || m.alt ? "\x1b\r" : "\r";
        case Key::Tab: return m.shift ? "\x1b[Z" : alt + "\t";
        case Key::Backspace: return alt + (m.ctrl ? "\b" : "\x7f");
        case Key::Escape: return alt + "\x1b";
        default: break;
    }
    const int mod = 1 + (m.shift ? 1 : 0) + (m.alt ? 2 : 0) + (m.ctrl ? 4 : 0);
    const std::string mods = mod > 1 ? ";" + std::to_string(mod) : "";
    if (k >= Key::Up && k <= Key::End) {
        const char f = "ABCDHF"[static_cast<int>(k) - static_cast<int>(Key::Up)];
        return (mod > 1 ? "\x1b[1" + mods : appCursor ? "\x1bO" : "\x1b[") + f;
    }
    if (k >= Key::F1 && k <= Key::F4) {
        const char f = "PQRS"[static_cast<int>(k) - static_cast<int>(Key::F1)];
        return (mod > 1 ? "\x1b[1" + mods : std::string("\x1bO")) + f;
    }
    static const int kPad[] = {2, 3, 5, 6}, kF5[] = {15, 17, 18, 19, 20, 21, 23, 24};
    const int n = k >= Key::F5 ? kF5[static_cast<int>(k) - static_cast<int>(Key::F5)]
                               : kPad[static_cast<int>(k) - static_cast<int>(Key::Insert)];
    return "\x1b[" + std::to_string(n) + mods + "~";
}

std::string Ctrl(char c, bool shift, bool alt) {
    int b = -1;
    if (c >= 'a' && c <= 'z') b = c - 'a' + 1;
    else if (c >= 'A' && c <= 'Z') b = c - 'A' + 1;
    else switch (c) {
        case ' ': case '@': case '2': b = 0; break;
        case '[': case '3': b = 27; break;
        case '\\': case '4': b = 28; break;
        case ']': case '5': b = 29; break;
        case '^': case '6': b = 30; break;
        case '_': case '/': case '7': b = 31; break;
        case '-': b = shift ? 31 : -1; break;
        case '8': b = 127; break;
        default: break;
    }
    if (b < 0) return {};
    return (alt ? "\x1b" : "") + std::string(1, static_cast<char>(b));
}

std::string Mouse(int button, bool press, int col, int row, Mods m, bool sgr) {
    int b = button + (m.shift ? 4 : 0) + (m.alt ? 8 : 0) + (m.ctrl ? 16 : 0);
    if (sgr)
        return "\x1b[<" + std::to_string(b) + ";" + std::to_string(col + 1) + ";" + std::to_string(row + 1) + (press ? "M" : "m");
    if (col > 222 || row > 222) return {};  // batas format lama
    if (!press) b |= 3;
    std::string s = "\x1b[M";
    for (int v : {32 + b, 33 + col, 33 + row}) s.push_back(static_cast<char>(v));
    return s;
}

std::string Paste(const std::string& utf8, bool bracketed) {
    std::string s;
    for (size_t i = 0; i < utf8.size(); ++i) {
        const char c = utf8[i];
        if (c == '\r' && i + 1 < utf8.size() && utf8[i + 1] == '\n') continue;
        // ESC dibuang: teks tempelan tidak boleh bisa mengakhiri mode tempel lalu "mengetik" perintah.
        if (c != '\x1b') s.push_back(c == '\n' ? '\r' : c);
    }
    return bracketed ? "\x1b[200~" + s + "\x1b[201~" : s;
}

}  // namespace terminput
