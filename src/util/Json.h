#pragma once
#include <yyjson/yyjson.h>

#include <string>

// Pembungkus tipis yyjson (baca) + helper validasi untuk F9 pada file JSON.
namespace json {

class Doc {
public:
    explicit Doc(const std::string& text);
    Doc(const char* data, size_t len);
    ~Doc();
    Doc(const Doc&) = delete;
    Doc& operator=(const Doc&) = delete;
    bool Ok() const { return m_doc != nullptr; }
    yyjson_val* Root() const;

private:
    yyjson_doc* m_doc = nullptr;
};

yyjson_val* Get(yyjson_val* v, const char* pointer);  // pointer gaya "/a/b/0"
std::string Str(yyjson_val* v, const char* pointer = "");
long long Int(yyjson_val* v, const char* pointer, long long def = 0);
bool Bool(yyjson_val* v, const char* pointer, bool def = false);
std::string Serialize(yyjson_mut_doc* doc);  // tidak membebaskan doc

struct Check {
    bool ok = true;
    size_t pos = 0;
    std::string message;
};
Check Validate(const std::string& text, bool lenient);  // lenient = .jsonc (komentar, trailing comma)

}  // namespace json
