#include "build/ErrorParser.h"

#include <wx/filename.h>

#include <regex>
#include <vector>

namespace {

enum class Kind { Javac, Maven, Python, Php, Rust, NodeStack, NodeHead, Psql, Mysql, Dart, DartAnalyze, Generic };

struct Pattern {
    Kind kind;
    std::regex re;
};

const std::vector<Pattern>& Patterns() {
    static const std::vector<Pattern> p = [] {
        auto R = [](const char* s) { return std::regex(s, std::regex::ECMAScript | std::regex::optimize); };
        return std::vector<Pattern>{
            {Kind::Maven, R(R"re(^\[(ERROR|WARNING)\]\s+(.+?\.java):\[(\d+),(\d+)\])re")},
            {Kind::Javac, R(R"re(^\s*(?:\[javac\]\s*)?(.+?\.java):(\d+):\s*(error|warning))re")},
            {Kind::Python, R(R"re(^\s*File "(.+?)", line (\d+))re")},
            {Kind::Php, R(R"re((Parse error|Fatal error|Warning|Notice|Deprecated)\b.*? in (.+?) on line (\d+))re")},
            {Kind::Rust, R(R"re(^\s*--> (.+?):(\d+):(\d+))re")},
            {Kind::NodeStack, R(R"re(\(?((?:[A-Za-z]:\\|/|file://)[^():]+?\.(?:js|mjs|cjs)):(\d+):(\d+)\)?)re")},
            {Kind::NodeHead, R(R"re(^((?:[A-Za-z]:\\|/)[^:]+?\.(?:js|mjs|cjs)):(\d+)\s*$)re")},
            {Kind::Psql, R(R"re(^psql:(.+?):(\d+):\s*(ERROR|WARNING|FATAL))re")},
            {Kind::Mysql, R(R"re(^ERROR \d+ \(\w+\) at line (\d+))re")},
            {Kind::Dart, R(R"re(^(.+?\.dart):(\d+):(\d+): (Error|Warning))re")},
            {Kind::DartAnalyze, R(R"re(^\s*(error|warning|info) (?:-|•) (?:.*? • )?(.+?\.dart):(\d+):(\d+))re")},
            {Kind::Generic, R(R"re(^(.+?\.(?:rs|py|php|js|java|sql|ya?ml|json|html?)):(\d+):(\d+):\s*(error|warning))re")},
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

}  // namespace

bool ParseErrorLine(const std::string& lineIn, const ErrorContext& ctx, ErrorLoc* out) {
    if (lineIn.empty() || lineIn.size() > 1000) return false;
    const std::string& line = lineIn;
    std::smatch m;
    for (const Pattern& p : Patterns()) {
        if (!std::regex_search(line, m, p.re)) continue;
        ErrorLoc loc;
        switch (p.kind) {
            case Kind::Maven:
                loc.warning = m[1] == "WARNING";
                loc.file = Resolve(m[2], ctx);
                loc.line = std::stoi(m[3]);
                loc.col = std::stoi(m[4]);
                break;
            case Kind::Javac:
                loc.file = Resolve(m[1], ctx);
                loc.line = std::stoi(m[2]);
                loc.warning = m[3] == "warning";
                break;
            case Kind::Python:
                if (m[1].str().front() == '<') return false;  // <frozen …>, <string>
                loc.file = Resolve(m[1], ctx);
                loc.line = std::stoi(m[2]);
                break;
            case Kind::Php:
                loc.warning = m[1] != "Parse error" && m[1] != "Fatal error";
                loc.file = Resolve(m[2], ctx);
                loc.line = std::stoi(m[3]);
                break;
            case Kind::Rust:
            case Kind::NodeStack:
            case Kind::Generic:
                if (m[1].str().find("node:internal") != std::string::npos) return false;
                loc.file = Resolve(m[1], ctx);
                loc.line = std::stoi(m[2]);
                loc.col = std::stoi(m[3]);
                break;
            case Kind::NodeHead:
                loc.file = Resolve(m[1], ctx);
                loc.line = std::stoi(m[2]);
                break;
            case Kind::Dart:
                loc.file = Resolve(m[1], ctx);
                loc.line = std::stoi(m[2]);
                loc.col = std::stoi(m[3]);
                loc.warning = m[4] == "Warning";
                break;
            case Kind::DartAnalyze:
                loc.warning = m[1] != "error";
                loc.file = Resolve(m[2], ctx);
                loc.line = std::stoi(m[3]);
                loc.col = std::stoi(m[4]);
                break;
            case Kind::Psql:
                loc.file = Resolve(m[1], ctx);
                loc.line = std::stoi(m[2]) + (m[1] == "<stdin>" ? ctx.lineOffset : 0);
                loc.warning = m[3] == "WARNING";
                break;
            case Kind::Mysql:
                if (ctx.stdinFile.empty()) return false;
                loc.file = ctx.stdinFile;
                loc.line = std::stoi(m[1]) + ctx.lineOffset;
                break;
        }
        if (loc.file.empty() || loc.line <= 0) return false;
        *out = loc;
        return true;
    }
    return false;
}
