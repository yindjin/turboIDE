#pragma once
#include <cstddef>

class EditorView;
struct Document;

// Auto-indent saat mengetik + re-indent, aturan per IndentFamily (lihat Languages.h).
// Kurung/kutip di dalam string & komentar diabaikan dengan membaca style lexer.
namespace indent {
void OnCharAdded(EditorView* ed, Document* d, int ch);
void Reindent(EditorView* ed, Document* d, int fromLine, int toLine);
// Tebak gaya indent file: tab, atau lebar spasi (2/3/4/8). false = tidak cukup data.
bool Detect(const char* text, size_t len, bool* useTabs, int* width);
// Skrip shell yang mencampur tab dan spasi: apakah satu tab di sana berarti 8 kolom?
bool ShellTabIsEight(const char* text, size_t len, int* width);
}
