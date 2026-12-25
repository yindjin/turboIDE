#pragma once
#include "util/Config.h"

#include <wx/string.h>

#include <functional>
#include <string>
#include <vector>

enum class AiProvider { Claude = 0, Gemini = 1, OpenAI = 2 };
enum class AiMode { None = 0, ApiKey = 1, Cli = 2 };

inline const char* ProviderName(AiProvider p) {
    return p == AiProvider::Claude ? "Claude" : p == AiProvider::Gemini ? "Gemini" : "OpenAI";
}
inline const char* ProviderKey(AiProvider p) {
    return p == AiProvider::Claude ? "claude" : p == AiProvider::Gemini ? "gemini" : "openai";
}
// CLI resmi milik vendor: login akun langganan dikerjakan oleh CLI ini sendiri.
inline const char* ProviderCli(AiProvider p) {
    return p == AiProvider::Claude ? "claude" : p == AiProvider::Gemini ? "gemini" : "codex";
}
inline wxString AiSecretService(AiProvider p) { return wxString("turboIDE.ai.") + ProviderKey(p); }
inline AiMode ModeOf(AiProvider p) {
    long m = config::Int(wxString("ai/") + ProviderKey(p) + "/mode", 0);
    return m == 1 ? AiMode::ApiKey : m == 2 ? AiMode::Cli : AiMode::None;
}
inline void SetModeOf(AiProvider p, AiMode m) {
    config::SetInt(wxString("ai/") + ProviderKey(p) + "/mode", static_cast<long>(m));
    config::Flush();
}

struct AiMessage {
    bool user;
    std::string text;
};

struct AiRequest {
    AiProvider provider = AiProvider::Claude;
    wxString model;
    std::vector<AiMessage> history;  // pesan terakhir = pesan baru dari user
    std::string system;
};

struct AiCallbacks {
    std::function<void(const std::string&)> onText;   // potongan jawaban (streaming)
    std::function<void(const std::string&)> onInfo;   // mis. dihentikan pengguna
    std::function<void(const std::string&)> onError;
    std::function<void()> onDone;
};
