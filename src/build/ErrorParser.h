#pragma once
#include <wx/string.h>

#include <string>

struct ErrorLoc {
    wxString file;
    int line = 0;  // 1-based, seperti pesan compiler
    int col = 0;
    bool warning = false;
};

struct ErrorContext {
    wxString cwd;        // untuk path relatif
    std::string script;  // skrip shell yang dijalankan: awal pesan error-nya
    wxString stdinFile;  // SQL lewat stdin: pesan merujuk file ini
    int lineOffset = 0;  // seleksi SQL dimulai di baris ini
};

// Kenali baris error/warning dari javac, Maven, Gradle, Ant, Python, PHP,
// rustc/cargo, Node, shell, psql, mysql. Klik baris di Output → lompat ke file:baris.
bool ParseErrorLine(const std::string& line, const ErrorContext& ctx, ErrorLoc* out);
