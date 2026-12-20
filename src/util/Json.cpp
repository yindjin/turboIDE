#include "util/Json.h"

#include <cstdlib>

namespace json {

Doc::Doc(const std::string& text) : Doc(text.data(), text.size()) {}

Doc::Doc(const char* data, size_t len) {
    m_doc = yyjson_read(data, len, YYJSON_READ_ALLOW_INVALID_UNICODE);
}

Doc::~Doc() {
    if (m_doc) yyjson_doc_free(m_doc);
}

yyjson_val* Doc::Root() const { return m_doc ? yyjson_doc_get_root(m_doc) : nullptr; }

yyjson_val* Get(yyjson_val* v, const char* pointer) {
    if (!v) return nullptr;
    if (!pointer || !*pointer) return v;
    return yyjson_ptr_get(v, pointer);
}

std::string Str(yyjson_val* v, const char* pointer) {
    yyjson_val* x = Get(v, pointer);
    if (!x || !yyjson_is_str(x)) return {};
    return std::string(yyjson_get_str(x), yyjson_get_len(x));
}

long long Int(yyjson_val* v, const char* pointer, long long def) {
    yyjson_val* x = Get(v, pointer);
    if (!x || !yyjson_is_num(x)) return def;
    return static_cast<long long>(yyjson_get_num(x));
}

bool Bool(yyjson_val* v, const char* pointer, bool def) {
    yyjson_val* x = Get(v, pointer);
    if (!x || !yyjson_is_bool(x)) return def;
    return yyjson_get_bool(x);
}

std::string Serialize(yyjson_mut_doc* doc) {
    size_t len = 0;
    char* s = yyjson_mut_write(doc, 0, &len);
    if (!s) return {};
    std::string out(s, len);
    std::free(s);
    return out;
}

Check Validate(const std::string& text, bool lenient) {
    Check c;
    yyjson_read_flag flg = 0;
    if (lenient) flg |= YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    yyjson_read_err err{};
    yyjson_doc* d = yyjson_read_opts(const_cast<char*>(text.data()), text.size(), flg, nullptr, &err);
    if (d) {
        yyjson_doc_free(d);
        return c;
    }
    c.ok = false;
    c.pos = err.pos;
    c.message = err.msg ? err.msg : "invalid JSON";
    return c;
}

}  // namespace json
