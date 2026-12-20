#pragma once
#include <wx/string.h>

#include <vector>
#include <utility>

// Semua aturan per bahasa ada di satu tabel data (Languages.cpp): lexer,
// keyword, indent default, token komentar. Menambah/menghapus bahasa = ubah tabel.
enum class LangId { Plain, Java, Python, PHP, JavaScript, HTML, Rust, MySQL, PostgreSQL, YAML, JSON, Dart };

enum class IndentFamily {
    None,    // teks biasa: salin indent baris sebelumnya
    Brace,   // { ( [  → Java, JS, PHP, Rust, JSON, Dart
    Python,  // ':' membuka blok
    Html,    // tag pembuka/penutup (+ JS/PHP tersemat)
    Sql,     // ( dan BEGIN … END
    Yaml     // 'key:' dan '- item'
};

// Token semantik → warna dipilih oleh Theme.
enum class Tok {
    Default, Comment, Keyword, Type, String, Number, Operator, Function, Annotation,
    Tag, Attribute, Variable, Property, Constant, Error, Escape, Regex
};

struct StyleMap {
    int style;
    Tok tok;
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

// Deteksi dari ekstensi / shebang. Untuk .sql dialek ditebak dari isi
// (fallback = preferensi proyek).
LangId DetectLang(const wxString& path, const char* head, size_t len, LangId sqlFallback);
LangId GuessSqlDialect(const char* text, size_t len, LangId fallback);
bool IsSql(LangId id);

bool IsCommentStyle(LangId id, int style);
bool IsStringStyle(LangId id, int style);
bool IsOperatorStyle(LangId id, int style);
bool IsPhpStyle(int style);  // style milik bagian <?php … ?> di lexer hypertext
