#pragma once

// String literal turboIDE ditulis UTF-8 ("…", "✔", "›"), dan konversi implisit
// char* → wxString memakai locale C proses. Di Linux, locale "C" (proses tanpa
// setlocale, atau LANG=C) membuat konversi itu gagal → teks kosong. Paksa
// LC_CTYPE ke UTF-8 bila perlu. macOS & Windows (manifest) sudah UTF-8.
#if defined(__unix__) && !defined(__APPLE__)
#include <clocale>
#include <cstring>
#include <langinfo.h>

inline void EnsureUtf8Locale() {
    std::setlocale(LC_CTYPE, "");
    const char* cs = nl_langinfo(CODESET);
    if (cs && std::strcmp(cs, "UTF-8") == 0) return;
    if (!std::setlocale(LC_CTYPE, "C.UTF-8")) std::setlocale(LC_CTYPE, "en_US.UTF-8");
}
#else
inline void EnsureUtf8Locale() {}
#endif
