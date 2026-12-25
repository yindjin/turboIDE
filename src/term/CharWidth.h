#pragma once

// Lebar satu karakter di terminal: 0 (aksen & penyambung), 1, atau 2 kolom (CJK, emoji).
int CharWidth(char32_t c);
