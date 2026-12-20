#include "ai/ApiBackend.h"

#include "util/Json.h"
#include "util/Secrets.h"

#include <wx/utils.h>

#include <algorithm>
#include <map>
#include <cctype>
#include <string>
#include <vector>

namespace {

std::map<int, wxString> g_sessionKeys;

void AddHeaders(wxWebRequest& req, AiProvider p, const wxString& key) {
    req.SetHeader("Content-Type", "application/json");
    if (p == AiProvider::Claude) {
        req.SetHeader("x-api-key", key);
        req.SetHeader("anthropic-version", "2023-06-01");
    } else if (p == AiProvider::OpenAI) {
        req.SetHeader("Authorization", "Bearer " + key);
    } else {
        req.SetHeader("x-goog-api-key", key);
    }
}

std::string BuildBody(const AiRequest& r) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    const std::string model = r.model.utf8_string();
    if (r.provider == AiProvider::Claude) {
        yyjson_mut_obj_add_strncpy(doc, root, "model", model.data(), model.size());
        yyjson_mut_obj_add_int(doc, root, "max_tokens", 8192);
        yyjson_mut_obj_add_bool(doc, root, "stream", true);
        if (!r.system.empty()) yyjson_mut_obj_add_strncpy(doc, root, "system", r.system.data(), r.system.size());
        yyjson_mut_val* msgs = yyjson_mut_obj_add_arr(doc, root, "messages");
        for (const AiMessage& m : r.history) {
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(doc, msgs);
            yyjson_mut_obj_add_str(doc, o, "role", m.user ? "user" : "assistant");
            yyjson_mut_obj_add_strncpy(doc, o, "content", m.text.data(), m.text.size());
        }
    } else if (r.provider == AiProvider::OpenAI) {
        yyjson_mut_obj_add_strncpy(doc, root, "model", model.data(), model.size());
        yyjson_mut_obj_add_bool(doc, root, "stream", true);
        if (!r.system.empty()) yyjson_mut_obj_add_strncpy(doc, root, "instructions", r.system.data(), r.system.size());
        yyjson_mut_val* input = yyjson_mut_obj_add_arr(doc, root, "input");
        for (const AiMessage& m : r.history) {
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(doc, input);
            yyjson_mut_obj_add_str(doc, o, "role", m.user ? "user" : "assistant");
            yyjson_mut_obj_add_strncpy(doc, o, "content", m.text.data(), m.text.size());
        }
    } else {
        if (!r.system.empty()) {
            yyjson_mut_val* si = yyjson_mut_obj_add_obj(doc, root, "systemInstruction");
            yyjson_mut_val* parts = yyjson_mut_obj_add_arr(doc, si, "parts");
            yyjson_mut_val* part = yyjson_mut_arr_add_obj(doc, parts);
            yyjson_mut_obj_add_strncpy(doc, part, "text", r.system.data(), r.system.size());
        }
        yyjson_mut_val* contents = yyjson_mut_obj_add_arr(doc, root, "contents");
        for (const AiMessage& m : r.history) {
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(doc, contents);
            yyjson_mut_obj_add_str(doc, o, "role", m.user ? "user" : "model");
            yyjson_mut_val* parts = yyjson_mut_obj_add_arr(doc, o, "parts");
            yyjson_mut_val* part = yyjson_mut_arr_add_obj(doc, parts);
            yyjson_mut_obj_add_strncpy(doc, part, "text", m.text.data(), m.text.size());
        }
    }
    std::string out = json::Serialize(doc);
    yyjson_mut_doc_free(doc);
    return out;
}

// Pengambil daftar model: objek sekali pakai yang menghapus dirinya sendiri.
class ModelLister : public wxEvtHandler {
public:
    ModelLister(AiProvider p, ApiBackend::ModelsDone done) : m_p(p), m_done(std::move(done)) {
        Bind(wxEVT_WEBREQUEST_STATE, &ModelLister::OnState, this);
    }
    bool Start(const wxString& key) {
        wxString url = BaseUrl(m_p);
        if (m_p == AiProvider::Claude) url += "/v1/models?limit=1000";
        else if (m_p == AiProvider::OpenAI) url += "/v1/models";
        else url += "/v1beta/models?pageSize=1000";
        m_req = wxWebSession::GetDefault().CreateRequest(this, url);
        if (!m_req.IsOk()) return false;
        AddHeaders(m_req, m_p, key);
        m_req.SetTimeouts(20000, 30000);
        m_req.Start();
        return true;
    }

private:
    void OnState(wxWebRequestEvent& e) {
        if (e.GetState() == wxWebRequest::State_Active || e.GetState() == wxWebRequest::State_Idle) return;
        std::vector<wxString> models;
        bool ok = false;
        wxString err;
        std::string body = e.GetResponse().IsOk() ? e.GetResponse().AsString().utf8_string() : std::string();
        if (e.GetState() == wxWebRequest::State_Completed) {
            json::Doc d(body);
            yyjson_val* list = json::Get(d.Root(), m_p == AiProvider::Gemini ? "/models" : "/data");
            size_t idx, max;
            yyjson_val* item;
            if (list && yyjson_is_arr(list)) {
                yyjson_arr_foreach(list, idx, max, item) {
                    std::string id = json::Str(item, m_p == AiProvider::Gemini ? "/name" : "/id");
                    if (id.empty()) continue;
                    if (m_p == AiProvider::Gemini) {
                        if (id.rfind("models/", 0) == 0) id = id.substr(7);
                        bool gen = false;
                        yyjson_val* methods = json::Get(item, "/supportedGenerationMethods");
                        size_t i2, m2;
                        yyjson_val* mv;
                        if (methods) yyjson_arr_foreach(methods, i2, m2, mv) gen = gen || json::Str(mv) == "generateContent";
                        if (!gen || id.find("gemini") == std::string::npos) continue;
                    } else if (m_p == AiProvider::OpenAI) {
                        bool chat = id.rfind("gpt-", 0) == 0 || (id.size() > 1 && id[0] == 'o' && isdigit((unsigned char)id[1])) ||
                                    id.rfind("chatgpt-", 0) == 0;
                        for (const char* bad : {"embedding", "tts", "whisper", "dall-e", "audio", "realtime", "transcribe",
                                                "image", "moderation", "search", "instruct"})
                            if (id.find(bad) != std::string::npos) chat = false;
                        if (!chat) continue;
                    }
                    models.push_back(wxString::FromUTF8(id));
                }
            }
            if (m_p == AiProvider::OpenAI) std::sort(models.rbegin(), models.rend());
            ok = true;
        } else {
            int status = e.GetResponse().IsOk() ? e.GetResponse().GetStatus() : 0;
            err = HttpErrorMessage(status, body, e.GetErrorDescription());
        }
        auto done = std::move(m_done);
        CallAfter([this] { delete this; });
        if (done) done(ok, models, err);
    }

    AiProvider m_p;
    ApiBackend::ModelsDone m_done;
    wxWebRequest m_req;
};

}  // namespace

wxString BaseUrl(AiProvider p) {
    wxString def = p == AiProvider::Claude   ? "https://api.anthropic.com"
                   : p == AiProvider::OpenAI ? "https://api.openai.com"
                                             : "https://generativelanguage.googleapis.com";
    wxString v = config::Str(wxString("ai/") + ProviderKey(p) + "/base_url", def);  // override untuk proxy/gateway
    while (v.EndsWith("/")) v.RemoveLast();
    return v;
}

wxString HttpErrorMessage(int status, const std::string& body, const wxString& fallback) {
    json::Doc d(body);
    std::string msg = json::Str(d.Root(), "/error/message");
    if (msg.empty()) msg = json::Str(d.Root(), "/0/error/message");
    if (msg.empty()) msg = json::Str(d.Root(), "/message");
    wxString out = status ? wxString::Format("HTTP %d", status) : wxString("Koneksi gagal");
    if (!msg.empty()) return out + ": " + wxString::FromUTF8(msg);
    if (!body.empty()) return out + ": " + wxString::FromUTF8(body.substr(0, 300));
    return fallback.empty() ? out : out + ": " + fallback;
}

wxString ApiBackend::ApiKey(AiProvider p) {
    wxString key;
    if (secrets::Load(AiSecretService(p), &key) && !key.empty()) return key;
    auto it = g_sessionKeys.find(static_cast<int>(p));
    if (it != g_sessionKeys.end()) return it->second;
    // Variabel environment standar (berguna bila turboIDE dijalankan dari terminal/CI).
    static const char* const kClaude[] = {"ANTHROPIC_API_KEY", nullptr};
    static const char* const kOpenAI[] = {"OPENAI_API_KEY", nullptr};
    static const char* const kGemini[] = {"GEMINI_API_KEY", "GOOGLE_API_KEY", nullptr};
    const char* const* vars = p == AiProvider::Claude ? kClaude : p == AiProvider::OpenAI ? kOpenAI : kGemini;
    for (; *vars; ++vars)
        if (wxGetEnv(*vars, &key) && !key.empty()) return key;
    return {};
}

bool ApiBackend::StoreApiKey(AiProvider p, const wxString& key) {
    if (secrets::Save(AiSecretService(p), "api-key", key)) return true;
    g_sessionKeys[static_cast<int>(p)] = key;  // keychain tidak ada: simpan hanya selama sesi
    return false;
}

void ApiBackend::ForgetApiKey(AiProvider p) {
    secrets::Delete(AiSecretService(p));
    g_sessionKeys.erase(static_cast<int>(p));
}

void ApiBackend::ListModels(AiProvider p, const wxString& key, ModelsDone done) {
    auto* lister = new ModelLister(p, done);
    if (!lister->Start(key)) {
        delete lister;
        if (done) done(false, {}, "wxWebRequest tidak tersedia di build ini");
    }
}

ApiBackend::ApiBackend() {
    Bind(wxEVT_WEBREQUEST_STATE, &ApiBackend::OnState, this);
    Bind(wxEVT_WEBREQUEST_DATA, &ApiBackend::OnData, this);
    m_sse.onEvent = [this](const std::string& ev, const std::string& data) { OnSse(ev, data); };
}

ApiBackend::~ApiBackend() {
    m_cb = {};
    if (m_busy && m_req.IsOk()) m_req.Cancel();
}

bool ApiBackend::Start(const AiRequest& r, AiCallbacks cb, wxString* err) {
    if (m_busy) {
        *err = "Permintaan sebelumnya masih berjalan.";
        return false;
    }
    wxString key = ApiKey(r.provider);
    if (key.empty()) {
        *err = "API key belum diatur — klik Login.";
        return false;
    }
    if (r.model.empty()) {
        *err = "Pilih model dulu.";
        return false;
    }
    wxString url = BaseUrl(r.provider);
    if (r.provider == AiProvider::Claude) url += "/v1/messages";
    else if (r.provider == AiProvider::OpenAI) url += "/v1/responses";
    else url += "/v1beta/models/" + r.model + ":streamGenerateContent?alt=sse";
    m_req = wxWebSession::GetDefault().CreateRequest(this, url);
    if (!m_req.IsOk()) {
        *err = "wxWebRequest tidak tersedia di build ini.";
        return false;
    }
    m_req.SetMethod("POST");
    AddHeaders(m_req, r.provider, key);
    m_req.SetHeader("Accept", "text/event-stream");
    m_req.SetData(wxString::FromUTF8(BuildBody(r)), "application/json");
    m_req.SetStorage(wxWebRequest::Storage_None);  // data datang lewat wxEVT_WEBREQUEST_DATA (streaming)
    m_req.SetTimeouts(30000, 300000);
    m_cb = std::move(cb);
    m_provider = r.provider;
    m_errBody.clear();
    m_sse.Reset();
    m_failed = false;
    m_busy = true;
    m_req.Start();
    return true;
}

void ApiBackend::Cancel() {
    if (m_busy && m_req.IsOk()) m_req.Cancel();
}

void ApiBackend::Detach() {
    m_cb = {};
    Cancel();
}

void ApiBackend::OnData(wxWebRequestEvent& e) {
    const char* p = static_cast<const char*>(e.GetDataBuffer());
    size_t n = e.GetDataSize();
    int status = m_req.IsOk() && m_req.GetResponse().IsOk() ? m_req.GetResponse().GetStatus() : 200;
    if (status >= 400) {
        if (m_errBody.size() < 65536) m_errBody.append(p, n);
        return;
    }
    m_sse.Feed(p, n);
}

void ApiBackend::OnSse(const std::string& event, const std::string& data) {
    if (data == "[DONE]") return;
    json::Doc d(data);
    yyjson_val* root = d.Root();
    if (!root) return;
    auto text = [this](const std::string& s) { if (!s.empty() && m_cb.onText) m_cb.onText(s); };
    auto error = [this](const std::string& s) {
        m_failed = true;
        if (m_cb.onError) m_cb.onError(s.empty() ? std::string("error") : s);
    };
    if (m_provider == AiProvider::Claude) {
        std::string type = json::Str(root, "/type");
        if (type == "content_block_delta" && json::Str(root, "/delta/type") == "text_delta") text(json::Str(root, "/delta/text"));
        else if (type == "error") error(json::Str(root, "/error/message"));
    } else if (m_provider == AiProvider::OpenAI) {
        std::string type = event.empty() ? json::Str(root, "/type") : event;
        if (type == "response.output_text.delta") text(json::Str(root, "/delta"));
        else if (type == "response.failed") error(json::Str(root, "/response/error/message"));
        else if (type == "error") {
            std::string m = json::Str(root, "/message");
            error(m.empty() ? json::Str(root, "/error/message") : m);
        }
    } else {
        yyjson_val* parts = json::Get(root, "/candidates/0/content/parts");
        size_t idx, max;
        yyjson_val* part;
        if (parts && yyjson_is_arr(parts))
            yyjson_arr_foreach(parts, idx, max, part) if (!json::Bool(part, "/thought")) text(json::Str(part, "/text"));
        std::string blocked = json::Str(root, "/promptFeedback/blockReason");
        if (!blocked.empty()) error("Diblokir oleh Gemini: " + blocked);
        std::string m = json::Str(root, "/error/message");
        if (!m.empty()) error(m);
    }
}

void ApiBackend::OnState(wxWebRequestEvent& e) {
    switch (e.GetState()) {
        case wxWebRequest::State_Completed:
            m_sse.Finish();
            Finish();
            break;
        case wxWebRequest::State_Failed:
        case wxWebRequest::State_Unauthorized: {
            int status = e.GetResponse().IsOk() ? e.GetResponse().GetStatus() : 0;
            if (m_cb.onError) m_cb.onError(HttpErrorMessage(status, m_errBody, e.GetErrorDescription()).utf8_string());
            Finish();
            break;
        }
        case wxWebRequest::State_Cancelled:
            if (m_cb.onInfo) m_cb.onInfo("Dihentikan.");
            Finish();
            break;
        default:
            break;
    }
}

void ApiBackend::Finish() {
    m_busy = false;
    m_req = wxWebRequest();
    auto done = m_cb.onDone;
    m_cb = {};
    if (done) done();
}
