#pragma once
#include <wx/string.h>

#include <string>
#include <utility>
#include <vector>

// Semua aturan per bahasa ada di satu tabel data (Languages.cpp): lexer,
// keyword, indent default, token komentar. Menambah/menghapus bahasa = ubah tabel.
enum class LangId {
    Plain, Java, Python, PHP, JavaScript, HTML, Rust, MySQL, PostgreSQL, YAML, JSON, Dart, Markdown, Shell, Log
};

enum class IndentFamily {
    None,    // teks biasa: salin indent baris sebelumnya
    Brace,   // { ( [  → Java, JS, PHP, Rust, JSON, Dart
    Python,  // ':' membuka blok
    Html,    // tag pembuka/penutup (+ JS/PHP tersemat)
    Sql,     // ( dan BEGIN … END
    Yaml,    // 'key:' dan '- item'
    Shell    // then … fi, do … done, case … esac, { ( (lihat ShellIndent)
};

// Token semantik → warna dipilih oleh Theme.
enum class Tok {
    Default, Comment, Keyword, Type, String, Number, Operator, Function, Annotation,
    Tag, Attribute, Variable, Property, Constant, Error, Escape, Regex, Dim
};

enum : int { kBold = 1, kItalic = 2, kBlock = 4 };  // kBlock = latar blok kode, sampai tepi kanan

struct StyleMap {
    int style;
    Tok tok;
    int attr = 0;
};

struct LangDef {
    LangId id;
    const char* name;        // ditampilkan di status bar & menu
    const char* extensions;  // dipisah spasi, huruf kecil, tanpa titik
    int lexer;               // wxSTC_LEX_*
    IndentFamily family;
    int indentWidth;
    const char* lineComment;  // nullptr = tidak ada
    const char* blockStart;
    const char* blockEnd;
    std::vector<const char*> keywords;  // indeks = keyword set Scintilla
    std::vector<std::pair<const char*, const char*>> props;
    std::vector<StyleMap> styles;
    std::vector<int> commentStyles;  // untuk deteksi komentar
    std::vector<int> stringStyles;   // string/char/heredoc
    std::vector<int> operatorStyles; // kurung dihitung hanya bila ber-style operator
};

const LangDef& GetLang(LangId id);
const std::vector<LangId>& AllLangs();
LangId LangFromName(const wxString& name);

// Baris "#!" di awal skrip: "#!/usr/bin/env -S bash -eu" → program "bash", path "" (dicari di PATH),
// args "-eu"; "#!/bin/sh" → program "sh", path "/bin/sh". Kosong bila tidak ada.
struct Shebang {
    std::string path, program;
    std::vector<std::string> args;
};
Shebang ParseShebang(const char* head, size_t len);
bool IsShellProgram(const std::string& program);  // sh, bash, zsh, …

// Deteksi dari ekstensi, nama file (.bashrc, app.log.1), atau shebang. Untuk .sql dialek
// ditebak dari isi (fallback = preferensi proyek).
LangId DetectLang(const wxString& path, const char* head, size_t len, LangId sqlFallback);
LangId GuessSqlDialect(const char* text, size_t len, LangId fallback);
bool IsSql(LangId id);

bool IsCommentStyle(LangId id, int style);
bool IsStringStyle(LangId id, int style);
bool IsOperatorStyle(LangId id, int style);
bool IsPhpStyle(int style);  // style milik bagian <?php … ?> di lexer hypertext
