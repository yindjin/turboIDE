#pragma once

// Daftar keyword untuk lexer Scintilla. SQL & PHP ditulis huruf kecil karena
// lexer-nya membandingkan secara case-insensitive.
namespace kw {
extern const char* const javaWords;
extern const char* const javaTypes;
extern const char* const jsWords;
extern const char* const jsGlobals;
extern const char* const pythonWords;
extern const char* const pythonBuiltins;
extern const char* const phpWords;
extern const char* const rustWords;
extern const char* const rustTypes;
extern const char* const mysqlMajor;
extern const char* const mysqlKeywords;
extern const char* const mysqlTypes;
extern const char* const mysqlFunctions;
extern const char* const pgKeywords;
extern const char* const pgTypes;
extern const char* const pgFunctions;
extern const char* const yamlWords;
extern const char* const jsonWords;
extern const char* const dartPrimary;
extern const char* const dartSecondary;
extern const char* const dartTertiary;
extern const char* const dartTypes;
extern const char* const shellWords;
}
