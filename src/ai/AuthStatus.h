#pragma once
#include "ai/AiTypes.h"

#include <functional>
#include <string>

// Login akun langganan dikerjakan CLI resmi vendor (claude / codex / gemini).
// turboIDE hanya menanyakan statusnya lewat perintah resmi CLI itu — token akun
// tidak pernah dibaca, disalin, atau disimpan oleh turboIDE.
namespace auth {

// Perintah login resmi yang langsung membuka browser; "" = CLI-nya menanyakan sendiri saat dijalankan.
wxString LoginArguments(AiProvider p);

enum State { Unknown = -1, LoggedOut = 0, LoggedIn = 1 };

// Keluaran `claude auth status --json` / `codex login status` → State.
int ParseStatus(AiProvider p, int exitCode, const std::string& output, wxString* detail);

// Async (tidak memblokir UI). done dipanggil di thread UI — langsung bila CLI
// tidak terpasang. Proses yang macet dihentikan setelah beberapa detik.
void Probe(AiProvider p, std::function<void(int state, const wxString& detail)> done);

// Halaman pembuatan API key, dan pengenal bentuk key per vendor (untuk mengisi
// otomatis dari clipboard setelah user menyalin key di halaman itu).
const char* ApiKeyUrl(AiProvider p);
bool LooksLikeApiKey(AiProvider p, const wxString& text);

}  // namespace auth
