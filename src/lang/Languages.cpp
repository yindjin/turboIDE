#include "lang/Languages.h"

#include "lang/Keywords.h"
#include "lang/LineStyler.h"

#include <wx/filename.h>
#include <wx/stc/stc.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <sstream>
#include <string>

namespace {

using T = Tok;

// Java & JavaScript memakai lexer cpp.
const std::vector<StyleMap> kCppStyles = {
    {wxSTC_C_COMMENT, T::Comment}, {wxSTC_C_COMMENTLINE, T::Comment}, {wxSTC_C_COMMENTDOC, T::Comment},
    {wxSTC_C_COMMENTLINEDOC, T::Comment}, {wxSTC_C_COMMENTDOCKEYWORD, T::Annotation},
    {wxSTC_C_COMMENTDOCKEYWORDERROR, T::Error}, {wxSTC_C_NUMBER, T::Number}, {wxSTC_C_WORD, T::Keyword},
    {wxSTC_C_WORD2, T::Type}, {wxSTC_C_GLOBALCLASS, T::Type}, {wxSTC_C_STRING, T::String},
    {wxSTC_C_CHARACTER, T::String}, {wxSTC_C_STRINGEOL, T::Error}, {wxSTC_C_VERBATIM, T::String},
    {wxSTC_C_STRINGRAW, T::String}, {wxSTC_C_TRIPLEVERBATIM, T::String}, {wxSTC_C_REGEX, T::Regex},
    {wxSTC_C_PREPROCESSOR, T::Annotation}, {wxSTC_C_OPERATOR, T::Operator}, {wxSTC_C_TASKMARKER, T::Annotation},
    {wxSTC_C_ESCAPESEQUENCE, T::Escape}, {wxSTC_C_USERLITERAL, T::Number}};

const std::vector<StyleMap> kPythonStyles = {
    {wxSTC_P_COMMENTLINE, T::Comment}, {wxSTC_P_COMMENTBLOCK, T::Comment}, {wxSTC_P_NUMBER, T::Number},
    {wxSTC_P_STRING, T::String}, {wxSTC_P_CHARACTER, T::String}, {wxSTC_P_TRIPLE, T::String},
    {wxSTC_P_TRIPLEDOUBLE, T::String}, {wxSTC_P_STRINGEOL, T::Error}, {wxSTC_P_FSTRING, T::String},
    {wxSTC_P_FCHARACTER, T::String}, {wxSTC_P_FTRIPLE, T::String}, {wxSTC_P_FTRIPLEDOUBLE, T::String},
    {wxSTC_P_WORD, T::Keyword}, {wxSTC_P_WORD2, T::Function}, {wxSTC_P_CLASSNAME, T::Type},
    {wxSTC_P_DEFNAME, T::Function}, {wxSTC_P_OPERATOR, T::Operator}, {wxSTC_P_DECORATOR, T::Annotation}};

// HTML & PHP: lexer hypertext (HTML + JS tersemat + PHP).
const std::vector<StyleMap> kHtmlStyles = {
    {wxSTC_H_TAG, T::Tag}, {wxSTC_H_TAGUNKNOWN, T::Tag}, {wxSTC_H_TAGEND, T::Tag},
    {wxSTC_H_ATTRIBUTE, T::Attribute}, {wxSTC_H_ATTRIBUTEUNKNOWN, T::Attribute}, {wxSTC_H_NUMBER, T::Number},
    {wxSTC_H_DOUBLESTRING, T::String}, {wxSTC_H_SINGLESTRING, T::String}, {wxSTC_H_VALUE, T::String},
    {wxSTC_H_COMMENT, T::Comment}, {wxSTC_H_XCCOMMENT, T::Comment}, {wxSTC_H_ENTITY, T::Constant},
    {wxSTC_H_XMLSTART, T::Annotation}, {wxSTC_H_XMLEND, T::Annotation}, {wxSTC_H_QUESTION, T::Annotation},
    {wxSTC_H_CDATA, T::String}, {wxSTC_H_SGML_DEFAULT, T::Annotation}, {wxSTC_H_SGML_COMMAND, T::Annotation},
    {wxSTC_H_SGML_DOUBLESTRING, T::String}, {wxSTC_H_SGML_COMMENT, T::Comment},
    {wxSTC_HJ_COMMENT, T::Comment}, {wxSTC_HJ_COMMENTLINE, T::Comment}, {wxSTC_HJ_COMMENTDOC, T::Comment},
    {wxSTC_HJ_NUMBER, T::Number}, {wxSTC_HJ_KEYWORD, T::Keyword}, {wxSTC_HJ_DOUBLESTRING, T::String},
    {wxSTC_HJ_SINGLESTRING, T::String}, {wxSTC_HJ_STRINGEOL, T::Error}, {wxSTC_HJ_SYMBOLS, T::Operator},
    {wxSTC_HJ_REGEX, T::Regex}, {wxSTC_HPHP_HSTRING, T::String}, {wxSTC_HPHP_SIMPLESTRING, T::String},
    {wxSTC_HPHP_WORD, T::Keyword}, {wxSTC_HPHP_NUMBER, T::Number}, {wxSTC_HPHP_VARIABLE, T::Variable},
    {wxSTC_HPHP_HSTRING_VARIABLE, T::Variable}, {wxSTC_HPHP_COMPLEX_VARIABLE, T::Variable},
    {wxSTC_HPHP_COMMENT, T::Comment}, {wxSTC_HPHP_COMMENTLINE, T::Comment}, {wxSTC_HPHP_OPERATOR, T::Operator}};

const std::vector<StyleMap> kRustStyles = {
    {wxSTC_RUST_COMMENTBLOCK, T::Comment}, {wxSTC_RUST_COMMENTLINE, T::Comment},
    {wxSTC_RUST_COMMENTBLOCKDOC, T::Comment}, {wxSTC_RUST_COMMENTLINEDOC, T::Comment},
    {wxSTC_RUST_NUMBER, T::Number}, {wxSTC_RUST_WORD, T::Keyword}, {wxSTC_RUST_WORD2, T::Type},
    {wxSTC_RUST_WORD3, T::Keyword}, {wxSTC_RUST_STRING, T::String}, {wxSTC_RUST_STRINGR, T::String},
    {wxSTC_RUST_CHARACTER, T::String}, {wxSTC_RUST_BYTESTRING, T::String}, {wxSTC_RUST_BYTESTRINGR, T::String},
    {wxSTC_RUST_BYTECHARACTER, T::String}, {wxSTC_RUST_OPERATOR, T::Operator}, {wxSTC_RUST_LIFETIME, T::Annotation},
    {wxSTC_RUST_MACRO, T::Annotation}, {wxSTC_RUST_LEXERROR, T::Error}};

const std::vector<StyleMap> kMysqlStyles = {
    {wxSTC_MYSQL_COMMENT, T::Comment}, {wxSTC_MYSQL_COMMENTLINE, T::Comment},
    {wxSTC_MYSQL_HIDDENCOMMAND, T::Comment}, {wxSTC_MYSQL_VARIABLE, T::Variable},
    {wxSTC_MYSQL_SYSTEMVARIABLE, T::Variable}, {wxSTC_MYSQL_KNOWNSYSTEMVARIABLE, T::Variable},
    {wxSTC_MYSQL_NUMBER, T::Number}, {wxSTC_MYSQL_MAJORKEYWORD, T::Keyword}, {wxSTC_MYSQL_KEYWORD, T::Keyword},
    {wxSTC_MYSQL_PROCEDUREKEYWORD, T::Keyword}, {wxSTC_MYSQL_DATABASEOBJECT, T::Type},
    {wxSTC_MYSQL_STRING, T::String}, {wxSTC_MYSQL_SQSTRING, T::String}, {wxSTC_MYSQL_DQSTRING, T::String},
    {wxSTC_MYSQL_OPERATOR, T::Operator}, {wxSTC_MYSQL_FUNCTION, T::Function},
    {wxSTC_MYSQL_QUOTEDIDENTIFIER, T::Property}, {wxSTC_MYSQL_PLACEHOLDER, T::Variable}};

const std::vector<StyleMap> kSqlStyles = {
    {wxSTC_SQL_COMMENT, T::Comment}, {wxSTC_SQL_COMMENTLINE, T::Comment}, {wxSTC_SQL_COMMENTDOC, T::Comment},
    {wxSTC_SQL_COMMENTLINEDOC, T::Comment}, {wxSTC_SQL_SQLPLUS_COMMENT, T::Comment},
    {wxSTC_SQL_NUMBER, T::Number}, {wxSTC_SQL_WORD, T::Keyword}, {wxSTC_SQL_WORD2, T::Type},
    {wxSTC_SQL_USER1, T::Function}, {wxSTC_SQL_STRING, T::String}, {wxSTC_SQL_CHARACTER, T::String},
    {wxSTC_SQL_OPERATOR, T::Operator}, {wxSTC_SQL_QOPERATOR, T::Operator},
    {wxSTC_SQL_QUOTEDIDENTIFIER, T::Property}, {wxSTC_SQL_COMMENTDOCKEYWORD, T::Annotation}};

const std::vector<StyleMap> kYamlStyles = {
    {wxSTC_YAML_COMMENT, T::Comment}, {wxSTC_YAML_IDENTIFIER, T::Property}, {wxSTC_YAML_KEYWORD, T::Constant},
    {wxSTC_YAML_NUMBER, T::Number}, {wxSTC_YAML_REFERENCE, T::Annotation}, {wxSTC_YAML_DOCUMENT, T::Keyword},
    {wxSTC_YAML_TEXT, T::String}, {wxSTC_YAML_ERROR, T::Error}, {wxSTC_YAML_OPERATOR, T::Operator}};

const std::vector<StyleMap> kJsonStyles = {
    {wxSTC_JSON_NUMBER, T::Number}, {wxSTC_JSON_STRING, T::String}, {wxSTC_JSON_STRINGEOL, T::Error},
    {wxSTC_JSON_PROPERTYNAME, T::Property}, {wxSTC_JSON_ESCAPESEQUENCE, T::Escape},
    {wxSTC_JSON_LINECOMMENT, T::Comment}, {wxSTC_JSON_BLOCKCOMMENT, T::Comment},
    {wxSTC_JSON_OPERATOR, T::Operator}, {wxSTC_JSON_URI, T::String}, {wxSTC_JSON_COMPACTIRI, T::String},
    {wxSTC_JSON_KEYWORD, T::Constant}, {wxSTC_JSON_LDKEYWORD, T::Keyword}, {wxSTC_JSON_ERROR, T::Error}};

// Dart / Flutter: lexer Dart Lexilla.
const std::vector<StyleMap> kDartStyles = {
    {wxSTC_DART_COMMENTLINE, T::Comment}, {wxSTC_DART_COMMENTLINEDOC, T::Comment},
    {wxSTC_DART_COMMENTBLOCK, T::Comment}, {wxSTC_DART_COMMENTBLOCKDOC, T::Comment},
    {wxSTC_DART_STRING_SQ, T::String}, {wxSTC_DART_STRING_DQ, T::String},
    {wxSTC_DART_TRIPLE_STRING_SQ, T::String}, {wxSTC_DART_TRIPLE_STRING_DQ, T::String},
    {wxSTC_DART_RAWSTRING_SQ, T::String}, {wxSTC_DART_RAWSTRING_DQ, T::String},
    {wxSTC_DART_TRIPLE_RAWSTRING_SQ, T::String}, {wxSTC_DART_TRIPLE_RAWSTRING_DQ, T::String},
    {wxSTC_DART_ESCAPECHAR, T::Escape}, {wxSTC_DART_IDENTIFIER_STRING, T::Variable},
    {wxSTC_DART_OPERATOR, T::Operator}, {wxSTC_DART_OPERATOR_STRING, T::Escape},
    {wxSTC_DART_SYMBOL_IDENTIFIER, T::Constant}, {wxSTC_DART_SYMBOL_OPERATOR, T::Constant},
    {wxSTC_DART_NUMBER, T::Number}, {wxSTC_DART_KEY, T::Property}, {wxSTC_DART_METADATA, T::Annotation},
    {wxSTC_DART_KW_PRIMARY, T::Keyword}, {wxSTC_DART_KW_SECONDARY, T::Keyword},
    {wxSTC_DART_KW_TERTIARY, T::Constant}, {wxSTC_DART_KW_TYPE, T::Type}, {wxSTC_DART_STRINGEOL, T::Error}};

const std::vector<StyleMap> kShellStyles = {
    {wxSTC_SH_ERROR, T::Error}, {wxSTC_SH_COMMENTLINE, T::Comment}, {wxSTC_SH_NUMBER, T::Number},
    {wxSTC_SH_WORD, T::Keyword}, {wxSTC_SH_STRING, T::String}, {wxSTC_SH_CHARACTER, T::String},
    {wxSTC_SH_OPERATOR, T::Operator}, {wxSTC_SH_SCALAR, T::Variable}, {wxSTC_SH_PARAM, T::Variable},
    {wxSTC_SH_BACKTICKS, T::String}, {wxSTC_SH_HERE_DELIM, T::Annotation}, {wxSTC_SH_HERE_Q, T::String}};

// Markdown & log diwarnai LineStyler, bukan lexer Scintilla.
const std::vector<StyleMap> kMarkdownStyles = {
    {markdown::Heading, T::Keyword, kBold}, {markdown::Strong, T::Default, kBold},
    {markdown::Emphasis, T::Default, kItalic}, {markdown::StrongEmphasis, T::Default, kBold | kItalic},
    {markdown::Strike, T::Dim}, {markdown::Code, T::String}, {markdown::CodeBlock, T::Default, kBlock},
    {markdown::Fence, T::Dim, kBlock}, {markdown::Link, T::Function}, {markdown::Url, T::Dim},
    {markdown::Marker, T::Operator}, {markdown::Quote, T::Dim, kItalic}, {markdown::Html, T::Tag},
    {markdown::Comment, T::Comment}, {markdown::Rule, T::Dim}, {markdown::FrontKey, T::Property}};

const std::vector<StyleMap> kLogStyles = {
    {logfile::Dim, T::Dim}, {logfile::String, T::String}, {logfile::Info, T::Function},
    {logfile::Warn, T::Type, kBold}, {logfile::Error, T::Error, kBold}};

const std::vector<int> kCppComment = {wxSTC_C_COMMENT, wxSTC_C_COMMENTLINE, wxSTC_C_COMMENTDOC,
                                      wxSTC_C_COMMENTLINEDOC, wxSTC_C_COMMENTDOCKEYWORD,
                                      wxSTC_C_COMMENTDOCKEYWORDERROR, wxSTC_C_TASKMARKER};
const std::vector<int> kCppString = {wxSTC_C_STRING, wxSTC_C_CHARACTER, wxSTC_C_STRINGEOL, wxSTC_C_VERBATIM,
                                     wxSTC_C_STRINGRAW, wxSTC_C_TRIPLEVERBATIM, wxSTC_C_REGEX,
                                     wxSTC_C_ESCAPESEQUENCE};
const std::vector<int> kHtmlComment = {wxSTC_H_COMMENT, wxSTC_H_XCCOMMENT, wxSTC_HJ_COMMENT,
                                       wxSTC_HJ_COMMENTLINE, wxSTC_HJ_COMMENTDOC, wxSTC_HPHP_COMMENT,
                                       wxSTC_HPHP_COMMENTLINE};
const std::vector<int> kHtmlString = {wxSTC_H_DOUBLESTRING, wxSTC_H_SINGLESTRING, wxSTC_H_VALUE, wxSTC_H_CDATA,
                                      wxSTC_HJ_DOUBLESTRING, wxSTC_HJ_SINGLESTRING, wxSTC_HJ_STRINGEOL,
                                      wxSTC_HJ_REGEX, wxSTC_HPHP_HSTRING, wxSTC_HPHP_SIMPLESTRING,
                                      wxSTC_HPHP_HSTRING_VARIABLE};

std::vector<LangDef> BuildTable() {
    std::vector<LangDef> v;
    v.push_back({LangId::Plain, "Plain Text", "txt text", wxSTC_LEX_NULL, IndentFamily::None, 4,
                 nullptr, nullptr, nullptr, {}, {}, {}, {}, {}, {}});
    v.push_back({LangId::Java, "Java", "java", wxSTC_LEX_CPP, IndentFamily::Brace, 4, "//", "/*", "*/",
                 {kw::javaWords, kw::javaTypes},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.comment", "1"}, {"lexer.cpp.track.preprocessor", "0"}},
                 kCppStyles, kCppComment, kCppString, {wxSTC_C_OPERATOR}});
    v.push_back({LangId::Python, "Python", "py pyw pyi", wxSTC_LEX_PYTHON, IndentFamily::Python, 4, "#",
                 nullptr, nullptr, {kw::pythonWords, kw::pythonBuiltins},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.quotes.python", "1"},
                  {"lexer.python.keywords2.no.sub.identifiers", "1"}},
                 kPythonStyles, {wxSTC_P_COMMENTLINE, wxSTC_P_COMMENTBLOCK},
                 {wxSTC_P_STRING, wxSTC_P_CHARACTER, wxSTC_P_TRIPLE, wxSTC_P_TRIPLEDOUBLE, wxSTC_P_STRINGEOL,
                  wxSTC_P_FSTRING, wxSTC_P_FCHARACTER, wxSTC_P_FTRIPLE, wxSTC_P_FTRIPLEDOUBLE},
                 {wxSTC_P_OPERATOR}});
    v.push_back({LangId::PHP, "PHP", "php phtml php3 php4 php5 phps", wxSTC_LEX_HTML, IndentFamily::Html, 4,
                 "//", "/*", "*/", {"", kw::jsWords, "", "", kw::phpWords},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.html", "1"}, {"fold.hypertext.comment", "1"}},
                 kHtmlStyles, kHtmlComment, kHtmlString, {wxSTC_HJ_SYMBOLS, wxSTC_HPHP_OPERATOR}});
    v.push_back({LangId::JavaScript, "JavaScript", "js mjs cjs jsx", wxSTC_LEX_CPP, IndentFamily::Brace, 2,
                 "//", "/*", "*/", {kw::jsWords, kw::jsGlobals},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.comment", "1"},
                  {"lexer.cpp.track.preprocessor", "0"}, {"lexer.cpp.backquoted.strings", "1"},
                  {"lexer.cpp.allow.dollars", "1"}},
                 kCppStyles, kCppComment, kCppString, {wxSTC_C_OPERATOR}});
    v.push_back({LangId::HTML, "HTML", "html htm xhtml", wxSTC_LEX_HTML, IndentFamily::Html, 2, nullptr,
                 "<!--", "-->", {"", kw::jsWords},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.html", "1"}, {"fold.hypertext.comment", "1"}},
                 kHtmlStyles, kHtmlComment, kHtmlString, {wxSTC_HJ_SYMBOLS, wxSTC_HPHP_OPERATOR}});
    v.push_back({LangId::Rust, "Rust", "rs", wxSTC_LEX_RUST, IndentFamily::Brace, 4, "//", "/*", "*/",
                 {kw::rustWords, kw::rustTypes}, {{"fold", "1"}, {"fold.compact", "0"}, {"fold.comment", "1"}},
                 kRustStyles,
                 {wxSTC_RUST_COMMENTBLOCK, wxSTC_RUST_COMMENTLINE, wxSTC_RUST_COMMENTBLOCKDOC,
                  wxSTC_RUST_COMMENTLINEDOC},
                 {wxSTC_RUST_STRING, wxSTC_RUST_STRINGR, wxSTC_RUST_CHARACTER, wxSTC_RUST_BYTESTRING,
                  wxSTC_RUST_BYTESTRINGR, wxSTC_RUST_BYTECHARACTER},
                 {wxSTC_RUST_OPERATOR}});
    v.push_back({LangId::Dart, "Dart / Flutter", "dart", wxSTC_LEX_DART, IndentFamily::Brace, 2, "//", "/*", "*/",
                 {kw::dartPrimary, kw::dartSecondary, kw::dartTertiary, kw::dartTypes}, {{"fold", "1"}}, kDartStyles,
                 {wxSTC_DART_COMMENTLINE, wxSTC_DART_COMMENTLINEDOC, wxSTC_DART_COMMENTBLOCK, wxSTC_DART_COMMENTBLOCKDOC},
                 {wxSTC_DART_STRING_SQ, wxSTC_DART_STRING_DQ, wxSTC_DART_TRIPLE_STRING_SQ, wxSTC_DART_TRIPLE_STRING_DQ,
                  wxSTC_DART_RAWSTRING_SQ, wxSTC_DART_RAWSTRING_DQ, wxSTC_DART_TRIPLE_RAWSTRING_SQ,
                  wxSTC_DART_TRIPLE_RAWSTRING_DQ, wxSTC_DART_ESCAPECHAR, wxSTC_DART_IDENTIFIER_STRING,
                  wxSTC_DART_OPERATOR_STRING, wxSTC_DART_STRINGEOL},
                 {wxSTC_DART_OPERATOR}});
    v.push_back({LangId::MySQL, "MySQL", "mysql", wxSTC_LEX_MYSQL, IndentFamily::Sql, 4, "-- ", "/*", "*/",
                 {kw::mysqlMajor, kw::mysqlKeywords, kw::mysqlTypes, kw::mysqlFunctions},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.comment", "1"}},
                 kMysqlStyles, {wxSTC_MYSQL_COMMENT, wxSTC_MYSQL_COMMENTLINE, wxSTC_MYSQL_HIDDENCOMMAND},
                 {wxSTC_MYSQL_STRING, wxSTC_MYSQL_SQSTRING, wxSTC_MYSQL_DQSTRING, wxSTC_MYSQL_QUOTEDIDENTIFIER},
                 {wxSTC_MYSQL_OPERATOR}});
    v.push_back({LangId::PostgreSQL, "PostgreSQL", "pgsql psql plpgsql", wxSTC_LEX_SQL, IndentFamily::Sql, 4,
                 "-- ", "/*", "*/", {kw::pgKeywords, kw::pgTypes, "", "", kw::pgFunctions},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.comment", "1"}, {"sql.backslash.escapes", "0"}},
                 kSqlStyles,
                 {wxSTC_SQL_COMMENT, wxSTC_SQL_COMMENTLINE, wxSTC_SQL_COMMENTDOC, wxSTC_SQL_COMMENTLINEDOC,
                  wxSTC_SQL_SQLPLUS_COMMENT},
                 {wxSTC_SQL_STRING, wxSTC_SQL_CHARACTER, wxSTC_SQL_QUOTEDIDENTIFIER},
                 {wxSTC_SQL_OPERATOR, wxSTC_SQL_QOPERATOR}});
    v.push_back({LangId::YAML, "YAML", "yaml yml", wxSTC_LEX_YAML, IndentFamily::Yaml, 2, "#", nullptr,
                 nullptr, {kw::yamlWords}, {{"fold", "1"}, {"fold.comment.yaml", "1"}}, kYamlStyles,
                 {wxSTC_YAML_COMMENT}, {wxSTC_YAML_TEXT}, {wxSTC_YAML_OPERATOR}});
    v.push_back({LangId::JSON, "JSON", "json jsonc geojson webmanifest", wxSTC_LEX_JSON, IndentFamily::Brace,
                 2, nullptr, nullptr, nullptr, {kw::jsonWords},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"lexer.json.allow.comments", "1"},
                  {"lexer.json.escape.sequence", "1"}},
                 kJsonStyles, {wxSTC_JSON_LINECOMMENT, wxSTC_JSON_BLOCKCOMMENT},
                 {wxSTC_JSON_STRING, wxSTC_JSON_STRINGEOL, wxSTC_JSON_PROPERTYNAME, wxSTC_JSON_URI,
                  wxSTC_JSON_COMPACTIRI, wxSTC_JSON_ESCAPESEQUENCE},
                 {wxSTC_JSON_OPERATOR}});
    v.push_back({LangId::Markdown, "Markdown", "md markdown mdown mkd", wxSTC_LEX_CONTAINER, IndentFamily::None, 2,
                 nullptr, "<!--", "-->", {}, {}, kMarkdownStyles, {markdown::Comment}, {}, {}});
    v.push_back({LangId::Shell, "Shell", "sh bash zsh ksh", wxSTC_LEX_BASH, IndentFamily::Shell, 2, "#", nullptr,
                 nullptr, {kw::shellWords},
                 {{"fold", "1"}, {"fold.compact", "0"}, {"fold.comment", "1"},
                  {"lexer.bash.styling.inside.string", "1"}, {"lexer.bash.styling.inside.backticks", "1"},
                  {"lexer.bash.styling.inside.parameter", "1"}, {"lexer.bash.styling.inside.heredoc", "1"},
                  {"lexer.bash.command.substitution", "1"}},
                 kShellStyles, {wxSTC_SH_COMMENTLINE},
                 {wxSTC_SH_STRING, wxSTC_SH_CHARACTER, wxSTC_SH_PARAM, wxSTC_SH_BACKTICKS, wxSTC_SH_HERE_DELIM,
                  wxSTC_SH_HERE_Q},
                 {wxSTC_SH_OPERATOR}});
    v.push_back({LangId::Log, "Log", "log", wxSTC_LEX_CONTAINER, IndentFamily::None, 4, nullptr, nullptr, nullptr,
                 {}, {}, kLogStyles, {}, {}, {}});
    return v;
}

const std::vector<LangDef>& Table() {
    static const std::vector<LangDef> table = BuildTable();
    return table;
}

bool Contains(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }

std::string Lower(const char* p, size_t n) {
    std::string s(p, n);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int CountOf(const std::string& hay, const char* needle) {
    int n = 0;
    for (size_t pos = hay.find(needle); pos != std::string::npos; pos = hay.find(needle, pos + 1)) ++n;
    return n;
}

}  // namespace

const LangDef& GetLang(LangId id) {
    for (const LangDef& d : Table())
        if (d.id == id) return d;
    return Table().front();
}

const std::vector<LangId>& AllLangs() {
    static const std::vector<LangId> ids = [] {
        std::vector<LangId> v;
        for (const LangDef& d : Table()) v.push_back(d.id);
        return v;
    }();
    return ids;
}

LangId LangFromName(const wxString& name) {
    for (const LangDef& d : Table())
        if (name.IsSameAs(d.name, false)) return d.id;
    return LangId::Plain;
}

bool IsSql(LangId id) { return id == LangId::MySQL || id == LangId::PostgreSQL; }

LangId GuessSqlDialect(const char* text, size_t len, LangId fallback) {
    std::string s = Lower(text, std::min<size_t>(len, 65536));
    int my = 0, pg = 0;
    my += CountOf(s, "`") ? 2 : 0;
    my += 3 * CountOf(s, "auto_increment") + 3 * CountOf(s, "engine=") + 3 * CountOf(s, "engine =");
    my += CountOf(s, "unsigned") + 2 * CountOf(s, "delimiter") + CountOf(s, "ifnull(");
    my += 2 * (CountOf(s, "tinyint") + CountOf(s, "mediumint") + CountOf(s, "longtext"));
    pg += 3 * CountOf(s, "$$") + 2 * CountOf(s, "serial") + 2 * CountOf(s, "::") + 2 * CountOf(s, "returning");
    pg += 2 * CountOf(s, "ilike") + 3 * CountOf(s, "plpgsql") + 2 * CountOf(s, "jsonb");
    pg += 2 * CountOf(s, "timestamptz") + 3 * CountOf(s, "create extension") + 2 * CountOf(s, "on conflict");
    pg += 2 * CountOf(s, "gen_random_uuid");
    if (my == pg) return fallback;
    return my > pg ? LangId::MySQL : LangId::PostgreSQL;
}

Shebang ParseShebang(const char* head, size_t len) {
    Shebang r;
    if (len < 3 || head[0] != '#' || head[1] != '!') return r;
    std::string line(head + 2, std::min<size_t>(len - 2, 254));
    line.resize(std::min(line.size(), line.find_first_of("\r\n")));
    std::istringstream in(line);
    std::vector<std::string> words;
    for (std::string w; in >> w;) words.push_back(w);
    size_t k = 0;
    const auto base = [](const std::string& p) { return p.substr(p.find_last_of('/') + 1); };
    if (!words.empty() && base(words[0]) == "env")  // lewati opsi env dan NAMA=nilai
        for (k = 1; k < words.size() && (words[k][0] == '-' || words[k].find('=') != std::string::npos);) ++k;
    if (k >= words.size()) return r;
    if (words[k].find('/') != std::string::npos) r.path = words[k];
    r.program = base(words[k]);
    r.args.assign(words.begin() + k + 1, words.end());
    return r;
}

bool IsShellProgram(const std::string& program) {
    for (const char* s : {"sh", "bash", "zsh", "dash", "ksh", "mksh", "ash"})
        if (program == s) return true;
    return false;
}

LangId DetectLang(const wxString& path, const char* head, size_t len, LangId sqlFallback) {
    const wxFileName fn(path);
    const wxString ext = fn.GetExt().Lower();
    if (ext == "sql") return GuessSqlDialect(head, len, sqlFallback);
    if (!ext.empty()) {
        for (const LangDef& d : Table()) {
            wxString list = wxString(" ") + d.extensions + " ";
            if (list.Find(" " + ext + " ") != wxNOT_FOUND) return d.id;
        }
    }
    const wxString name = fn.GetFullName().Lower();
    if (name.Contains(".log.")) return LangId::Log;  // log yang sudah dirotasi: app.log.1, app.log.2026-12-25
    for (const char* s : {".bashrc", ".bash_profile", ".bash_aliases", ".bash_logout", ".profile", ".zshrc", ".zshenv",
                          ".zprofile", ".zlogin", ".zlogout"})
        if (name == s) return LangId::Shell;
    // Shebang untuk skrip tanpa ekstensi.
    const std::string program = ParseShebang(head, len).program;
    if (program.find("python") != std::string::npos) return LangId::Python;
    if (program.find("node") != std::string::npos) return LangId::JavaScript;
    if (program.find("php") != std::string::npos) return LangId::PHP;
    if (IsShellProgram(program)) return LangId::Shell;
    return LangId::Plain;
}

bool IsCommentStyle(LangId id, int style) { return Contains(GetLang(id).commentStyles, style); }
bool IsStringStyle(LangId id, int style) { return Contains(GetLang(id).stringStyles, style); }
bool IsOperatorStyle(LangId id, int style) { return Contains(GetLang(id).operatorStyles, style); }
bool IsPhpStyle(int style) {
    return style == wxSTC_HPHP_COMPLEX_VARIABLE || (style >= wxSTC_HPHP_DEFAULT && style <= wxSTC_HPHP_OPERATOR);
}
