#pragma once

class EditorView;
struct Document;

// Indentasi skrip shell. Bloknya dibuka dan ditutup oleh kata (then … fi, do … done, case … esac), satu
// perintah bisa bersambung ke baris berikutnya, dan isi string/heredoc tidak boleh digeser sama sekali.
namespace shellindent {

int AfterNewline(EditorView* ed, Document* d, int prev);  // indent untuk baris sesudah `prev`
void OnChar(EditorView* ed, Document* d, int ch);         // "fi", "done", … yang baru diketik mundur sendiri
void Reindent(EditorView* ed, Document* d, int from, int to);

}  // namespace shellindent
