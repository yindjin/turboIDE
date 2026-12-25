#include "build/ErrorParser.h"

#include <wx/filename.h>

#include <charconv>
#include <exception>
#include <regex>
#include <vector>

namespace {

enum class Kind { Javac, Maven, Python, Php, Rust, NodeStack, NodeHead, Psql, Mysql, Dart, DartAnalyze, Generic };

struct Pattern {
    Kind kind;
    std::regex re;
    std::vector<const char*> needles;  // regex hanya dicoba bila salah satu ada (cepat untuk output besar)
};

const std::vector<Pattern>& Patterns() {
    static const std::vector<Pattern> p = [] {
        auto R = [](const char* s) { return std::regex(s, std::regex::ECMAScript | std::regex::optimize); };
        return std::vector<Pattern>{
            {Kind::Maven, R(R"re(^\[(ERROR|WARNING)\]\s+(.+?\.java):\[(\d+),(\d+)\])re"), {"[ERROR]", "[WARNING]"}},
            {Kind::Javac, R(R"re(^\s*(?:\[javac\]\s*)?(.+?\.java):(\d+):\s*(error|warning))re"), {".java:"}},
            {Kind::Python, R(R"re(^\s*File "(.+?)", line (\d+))re"), {"File \""}},
            {Kind::Php, R(R"re((Parse error|Fatal error|Warning|Notice|Deprecated)\b.*? in (.+?) on line (\d+))re"), {" on line "}},
            {Kind::Rust, R(R"re(^\s*--> (.+?):(\d+):(\d+))re"), {"--> "}},
            {Kind::NodeStack, R(R"re(\(?((?:[A-Za-z]:\\|/|file://)[^():]+?\.(?:js|mjs|cjs)):(\d+):(\d+)\)?)re"), {"js:"}},
            {Kind::NodeHead, R(R"re(^((?:[A-Za-z]:\\|/)[^:]+?\.(?:js|mjs|cjs)):(\d+)\s*$)re"), {"js:"}},
            {Kind::Psql, R(R"re(^psql:(.+?):(\d+):\s*(ERROR|WARNING|FATAL))re"), {"psql:"}},
            {Kind::Mysql, R(R"re(^ERROR \d+ \(\w+\) at line (\d+))re"), {" at line "}},
            {Kind::Dart, R(R"re(^(.+?\.dart):(\d+):(\d+): (Error|Warning))re"), {".dart:"}},
            {Kind::DartAnalyze, R(R"re(^\s*(error|warning|info) (?:-|•) (?:.*? • )?(.+?\.dart):(\d+):(\d+))re"), {".dart:"}},
            {Kind::Generic, R(R"re(^(.+?\.(?:rs|py|php|js|java|sql|ya?ml|json|html?)):(\d+):(\d+):\s*(error|warning))re"), {"error", "warning"}},
        };
    }();
    return p;
}

wxString Resolve(const std::string& raw, const ErrorContext& ctx) {
    wxString f = wxString::FromUTF8(raw);
    if (f.StartsWith("file://")) f = wxFileName::URLToFileName(f).GetFullPath();
    if (f == "<stdin>" || f == "-") return ctx.stdinFile;
    wxFileName fn(f);
    if (!fn.IsAbsolute() && !ctx.cwd.empty()) fn.MakeAbsolute(ctx.cwd);
    fn.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    return fn.GetFullPath();
}

// Angka dari output program: tolak yang tidak masuk akal, jangan pernah throw
// (std::stoi pada "99999999999999" melempar out_of_range → aplikasi mati).
int Num(const std::ssub_match& sm) {
    if (!sm.matched) return 0;
    const std::string s = sm.str();
    long long v = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || v <= 0 || v > 10000000) return -1;
    return static_cast<int>(v);
}

bool HasAny(const std::string& line, const std::vector<const char*>& needles) {
    for (const char* n : needles)
        if (line.find(n) != std::string::npos) return true;
    return needles.empty();
}

// bash & ksh "x.sh: line 12: pesan" (kata "line" mengikuti bahasa sistem), dash "x.sh: 12: pesan",
// zsh "x.sh:12: pesan", ksh "x.sh: syntax error at line 12: pesan", mksh "x.sh[12]: pesan".
bool ParseShell(const std::string& line, const ErrorContext& ctx, ErrorLoc* out) {
    size_t end = 0;  // akhir nama file: skrip yang dijalankan, atau skrip lain yang dipanggilnya
    if (!ctx.script.empty() && line.compare(0, ctx.script.size(), ctx.script) == 0) end = ctx.script.size();
    for (const char* ext : {".sh:", ".sh[", ".bash:", ".zsh:", ".ksh:", ".ksh["}) {
        const size_t p = end ? std::string::npos : line.find(ext);
        if (p != std::string::npos && p > 0) end = line.find_first_of(":[", p);
    }
    if (end == 0) return false;
    static const std::regex re(R"re(^(?:: ?(?:[^\s:\d]+ |syntax error at line )?(\d+)|\[(\d+)\]): )re",
                               std::regex::ECMAScript | std::regex::optimize);
    std::smatch m;
    if (!std::regex_search(line.begin() + end, line.end(), m, re)) return false;
    out->file = Resolve(line.substr(0, end), ctx);
    out->line = Num(m[1].matched ? m[1] : m[2]);
    out->warning = line.find(": warning: ", end) != std::string::npos;
    return out->line > 0;
}

}  // namespace

static bool ParseImpl(const std::string& line, const ErrorContext& ctx, ErrorLoc* out) {
    if (ParseShell(line, ctx, out)) return true;
    std::smatch m;
    for (const Pattern& p : Patterns()) {
        if (!HasAny(line, p.needles) || !std::regex_search(line, m, p.re)) continue;
        ErrorLoc loc;
        switch (p.kind) {
            case Kind::Maven:
                loc.warning = m[1] == "WARNING";
                loc.file = Resolve(m[2], ctx);
                loc.line = Num(m[3]);
                loc.col = Num(m[4]);
                break;
            case Kind::Javac:
                loc.file = Resolve(m[1], ctx);
                loc.line = Num(m[2]);
                loc.warning = m[3] == "warning";
                break;
            case Kind::Python:
                if (m[1].str().front() == '<') return false;  // <frozen …>, <string>
                loc.file = Resolve(m[1], ctx);
                loc.line = Num(m[2]);
                break;
            case Kind::Php:
                loc.warning = m[1] != "Parse error" && m[1] != "Fatal error";
                loc.file = Resolve(m[2], ctx);
                loc.line = Num(m[3]);
                break;
            case Kind::Rust:
            case Kind::NodeStack:
            case Kind::Generic:
                if (m[1].str().find("node:internal") != std::string::npos) return false;
                loc.file = Resolve(m[1], ctx);
                loc.line = Num(m[2]);
                loc.col = Num(m[3]);
                break;
            case Kind::NodeHead:
                loc.file = Resolve(m[1], ctx);
                loc.line = Num(m[2]);
                break;
            case Kind::Dart:
                loc.file = Resolve(m[1], ctx);
                loc.line = Num(m[2]);
                loc.col = Num(m[3]);
                loc.warning = m[4] == "Warning";
                break;
            case Kind::DartAnalyze:
                loc.warning = m[1] != "error";
                loc.file = Resolve(m[2], ctx);
                loc.line = Num(m[3]);
                loc.col = Num(m[4]);
                break;
            case Kind::Psql:
                loc.file = Resolve(m[1], ctx);
                loc.line = Num(m[2]);
                if (loc.line <= 0) return false;
                loc.line += m[1] == "<stdin>" ? ctx.lineOffset : 0;
                loc.warning = m[3] == "WARNING";
                break;
            case Kind::Mysql:
                if (ctx.stdinFile.empty()) return false;
                loc.file = ctx.stdinFile;
                loc.line = Num(m[1]);
                if (loc.line <= 0) return false;
                loc.line += ctx.lineOffset;
                break;
        }
        if (loc.file.empty() || loc.line <= 0 || loc.col < 0) return false;
        *out = loc;
        return true;
    }
    return false;
}

bool ParseErrorLine(const std::string& line, const ErrorContext& ctx, ErrorLoc* out) {
    if (line.empty() || line.size() > 1000) return false;
    if (line.find_first_of("0123456789") == std::string::npos) return false;  // semua pola butuh nomor baris
    try {
        return ParseImpl(line, ctx, out);
    } catch (const std::exception&) {  // mis. regex_error pada baris aneh: anggap teks biasa
        return false;
    }
}
