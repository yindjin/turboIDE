#pragma once
#include <cstddef>
#include <string>
#include <vector>

// Pewarna untuk dua format yang tidak punya lexer memadai di Lexilla: Markdown (yang bawaan tidak
// mengenali "(`kode`)" dan "``` bash") dan log. Murni teks → satu byte style per byte teks, tanpa wx;
// dipanggil EditorView saat Scintilla meminta warna, jadi tidak ada data tambahan yang disimpan.
namespace markdown {

enum Style : char {
    Text, Heading, Strong, Emphasis, StrongEmphasis, Strike, Code, CodeBlock, Fence, Link, Url, Marker, Quote,
    Html, Comment, Rule, FrontKey
};

// Satu blok (paragraf, isi pagar ```, …) bisa mencakup beberapa baris dan bergantung pada baris
// sesudahnya, jadi pewarnaan ulang selalu dimulai dari baris yang keadaannya ber-bit ini.
constexpr int kBlockStart = 1;

struct Coloured {
    std::string styles;       // untuk text[begin …]
    std::vector<int> states;  // keadaan di awal tiap baris yang diwarnai, ditambah satu untuk baris sesudahnya
};

// begin = awal baris ber-kBlockStart, state = keadaan baris itu (0 di awal dokumen). Berhenti di akhir
// blok yang memuat `end`, jadi hasilnya bisa melewati `end`.
Coloured Colour(const char* text, size_t len, size_t begin, size_t end, int state);

}  // namespace markdown

namespace logfile {

enum Style : char { Text, Dim, String, Info, Warn, Error };

// text = baris-baris utuh. Tiap baris berdiri sendiri. styles harus muat len byte.
void Colour(const char* text, size_t len, char* styles);

}  // namespace logfile
