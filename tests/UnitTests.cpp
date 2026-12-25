// Uji logika non-GUI: parser error, deteksi bahasa/indent, rencana build,
// validasi JSON, parser SSE. Jalankan: ctest atau ./turbo_tests
#include "ai/AgentRef.h"
#include "ai/AuthStatus.h"
#include "ai/SseParser.h"
#include "build/BuildPlan.h"
#include "build/ErrorParser.h"
#include "build/SshTunnel.h"
#include "build/Toolchains.h"
#include "editor/Document.h"
#include "editor/FileIO.h"
#include "editor/Indent.h"
#include "git/Git.h"
#include "lang/Languages.h"
#include "lang/LineStyler.h"
#include "term/TermInput.h"
#include "term/TermText.h"
#include "term/VtScreen.h"
#include "util/Config.h"
#include "util/Argv.h"
#include "util/Json.h"
#include "util/ShellEnv.h"
#include "util/StdinFeeder.h"
#include "util/Utf8Locale.h"

#include <wx/app.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/process.h>
#include <wx/stdpaths.h>
#include <wx/stc/stc.h>
#include <wx/stopwatch.h>
#include <wx/utils.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#ifndef __WXMSW__
#include <sys/stat.h>
#include <unistd.h>
#endif

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (cond) ++g_pass;                                                           \
        else { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static wxString g_tmp;
static wxString g_fakeTool;  // executable yang pasti ada di semua OS (test ini sendiri)

// Path dalam bentuk yang sama dengan hasil ErrorParser (native, absolut).
static wxString Norm(const wxString& posix) {
    wxFileName fn(posix);
    fn.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    return fn.GetFullPath();
}
static const wxString kSep(wxFileName::GetPathSeparator());

static wxString Make(const wxString& rel, const std::string& content) {
    wxFileName fn(g_tmp + "/" + rel);
    wxFileName::Mkdir(fn.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxFile f(fn.GetFullPath(), wxFile::write);
    f.Write(content.data(), content.size());
    return fn.GetFullPath();
}

static ErrorLoc Parse(const std::string& line, const ErrorContext& ctx = {}) {
    ErrorLoc loc;
    if (!ParseErrorLine(line, ctx, &loc)) loc.line = -1;
    return loc;
}

static bool Has(const wxArrayString& a, const wxString& s) { return a.Index(s) != wxNOT_FOUND; }

static void TestUtf8Literals() {
    wxString s = "build.xml tidak punya target 'run' › Java Build Tool …";
    CHECK(!s.empty() && s.Contains("›") && s.Contains("run"));
}

static void TestErrorParser() {
    ErrorLoc l = Parse("/p/src/app/Hello.java:7: error: ';' expected");
    CHECK(l.file == Norm("/p/src/app/Hello.java") && l.line == 7 && !l.warning);
    l = Parse("    [javac] /p/A.java:3: warning: [deprecation] x");
    CHECK(l.file == Norm("/p/A.java") && l.line == 3 && l.warning);
    l = Parse("[ERROR] /p/src/main/java/A.java:[12,5] cannot find symbol");
    CHECK(l.file == Norm("/p/src/main/java/A.java") && l.line == 12 && l.col == 5);
    l = Parse("  File \"/p/hello.py\", line 4, in <module>");
    CHECK(l.file == Norm("/p/hello.py") && l.line == 4);
    CHECK(Parse("  File \"<frozen runpy>\", line 88, in _run_code").line == -1);
    l = Parse("PHP Parse error:  syntax error, unexpected end of file in /p/index.php on line 9");
    CHECK(l.file == Norm("/p/index.php") && l.line == 9 && !l.warning);
    ErrorContext cwd;
    cwd.cwd = "/p";
    l = Parse("  --> src/main.rs:3:5", cwd);
    CHECK(l.file == Norm("/p/src/main.rs") && l.line == 3 && l.col == 5);
    l = Parse("    at Object.<anonymous> (/p/app.js:5:9)");
    CHECK(l.file == Norm("/p/app.js") && l.line == 5 && l.col == 9);
    ErrorContext sql;
    sql.stdinFile = "/p/q.sql";
    sql.lineOffset = 10;
    l = Parse("psql:<stdin>:3: ERROR:  syntax error at or near \"SELEC\"", sql);
    CHECK(l.file == "/p/q.sql" && l.line == 13);
    sql.lineOffset = 0;
    l = Parse("ERROR 1064 (42000) at line 2: You have an error in your SQL syntax", sql);
    CHECK(l.file == "/p/q.sql" && l.line == 2);
    CHECK(Parse("ERROR 2002 (HY000): Can't connect to server on '127.0.0.1' (36)", sql).line == -1);
    ErrorContext proj;
    proj.cwd = "/p";
    l = Parse("lib/main.dart:5:3: Error: Undefined name 'x'.", proj);
    CHECK(l.file == Norm("/p/lib/main.dart") && l.line == 5 && l.col == 3 && !l.warning);
    l = Parse("  error - lib/main.dart:7:9 - Undefined name 'y'. - undefined_identifier", proj);
    CHECK(l.file == Norm("/p/lib/main.dart") && l.line == 7 && l.col == 9 && !l.warning);
    l = Parse("   info • Use 'const' with the constructor • lib/main.dart:12:14 • prefer_const_constructors", proj);
    CHECK(l.file == Norm("/p/lib/main.dart") && l.line == 12 && l.warning);
    CHECK(Parse("hello world").line == -1);
    CHECK(Parse("BUILD SUCCESSFUL in 1s").line == -1);
}

static void TestShellErrors() {
    ErrorContext ctx;
    ctx.cwd = Norm("/tmp/proyek");
    ctx.script = "/tmp/proyek/my build";  // tanpa ekstensi, dengan spasi
    const wxString script = Norm("/tmp/proyek/my build");
    const auto at = [&](const std::string& line, const wxString& file, int n) {
        const ErrorLoc l = Parse(line, ctx);
        return l.file == file && l.line == n;
    };
    CHECK(at("/tmp/proyek/my build: line 4: syntax error: unexpected end of file", script, 4));
    CHECK(at("/tmp/proyek/my build: baris 12: foo: perintah tidak ditemukan", script, 12));  // bash berbahasa Indonesia
    CHECK(at("/tmp/proyek/my build: 2: Syntax error: \"fi\" unexpected", script, 2));          // dash
    CHECK(at("/tmp/proyek/my build:3: command not found: foo", script, 3));                   // zsh
    CHECK(at("/tmp/proyek/my build: syntax error at line 5: `fi' unexpected", script, 5));    // ksh
    CHECK(at("/tmp/proyek/my build[7]: foo: not found", script, 7));                          // mksh
    CHECK(at("lib/util.sh: line 9: foo: command not found", Norm("/tmp/proyek/lib/util.sh"), 9));
    CHECK(Parse("/tmp/proyek/my build: line 9: warning: here-document at line 3", ctx).warning);
    CHECK(Parse("f:1: command not found: foo", ctx).line == -1);  // zsh: baris di dalam fungsi, bukan di file
    CHECK(Parse("selesai: 12: ok", ctx).line == -1);
    CHECK(Parse("unduh a.sh: 100% 12:30", ctx).line == -1);
    CHECK(Parse("/tmp/proyek/my build: line 99999999999: x", ctx).line == -1);
}

static void TestErrorParserRobust() {
    // Nomor baris raksasa dari output program: dulu std::stoi melempar out_of_range dan
    // aplikasi tertutup. Sekarang baris itu dianggap teks biasa.
    CHECK(Parse("  File \"a.py\", line 99999999999999").line == -1);
    CHECK(Parse("  File \"a.py\", line 99999999999999999999999999").line == -1);
    CHECK(Parse("x.rs:99999999999999999999:1: error: x").line == -1);
    CHECK(Parse("   --> src/main.rs:3:99999999999999999999").line == -1);
    CHECK(Parse("Main.java:0: error: x").line == -1);
    ErrorContext sql;
    sql.stdinFile = Norm("/tmp/q.sql");
    sql.lineOffset = 2147483000;  // offset + nomor baris tidak boleh meluap
    CHECK(Parse("ERROR 1064 (42000) at line 99999999999: x", sql).line == -1);
    CHECK(Parse("  File \"/x/a.py\", line 12").line == 12);  // baris normal tetap dikenali
    std::string longLine(5000, '9');
    CHECK(Parse("  File \"a.py\", line " + longLine).line == -1);
}

static void TestLanguages() {
    CHECK(DetectLang("a.java", nullptr, 0, LangId::MySQL) == LangId::Java);
    CHECK(DetectLang("a.py", nullptr, 0, LangId::MySQL) == LangId::Python);
    CHECK(DetectLang("a.php", nullptr, 0, LangId::MySQL) == LangId::PHP);
    CHECK(DetectLang("a.mjs", nullptr, 0, LangId::MySQL) == LangId::JavaScript);
    CHECK(DetectLang("a.htm", nullptr, 0, LangId::MySQL) == LangId::HTML);
    CHECK(DetectLang("a.rs", nullptr, 0, LangId::MySQL) == LangId::Rust);
    CHECK(DetectLang("a.yml", nullptr, 0, LangId::MySQL) == LangId::YAML);
    CHECK(DetectLang("a.jsonc", nullptr, 0, LangId::MySQL) == LangId::JSON);
    CHECK(DetectLang("a.pgsql", nullptr, 0, LangId::MySQL) == LangId::PostgreSQL);
    CHECK(DetectLang("main.dart", nullptr, 0, LangId::MySQL) == LangId::Dart);
    CHECK(GetLang(LangId::Dart).family == IndentFamily::Brace && GetLang(LangId::Dart).indentWidth == 2);
    const std::string my = "CREATE TABLE `t` (id INT AUTO_INCREMENT) ENGINE=InnoDB;";
    const std::string pg = "CREATE TABLE t (id BIGSERIAL, j JSONB); SELECT x::text FROM t RETURNING id;";
    CHECK(DetectLang("q.sql", my.data(), my.size(), LangId::PostgreSQL) == LangId::MySQL);
    CHECK(DetectLang("q.sql", pg.data(), pg.size(), LangId::MySQL) == LangId::PostgreSQL);
    CHECK(DetectLang("q.sql", "SELECT 1;", 9, LangId::PostgreSQL) == LangId::PostgreSQL);  // fallback proyek
    const char* sh = "#!/usr/bin/env python3\nprint(1)\n";
    CHECK(DetectLang("script", sh, std::strlen(sh), LangId::MySQL) == LangId::Python);
    for (LangId id : AllLangs()) CHECK(GetLang(id).id == id);
    CHECK(GetLang(LangId::YAML).family == IndentFamily::Yaml);
    CHECK(GetLang(LangId::JSON).family == IndentFamily::Brace);
}

static LangId Detect(const wxString& path, const std::string& head = {}) {
    return DetectLang(path, head.data(), head.size(), LangId::MySQL);
}

static void TestTextLanguages() {
    CHECK(Detect("README.md") == LangId::Markdown && Detect("/a/CHANGELOG.MARKDOWN") == LangId::Markdown);
    CHECK(Detect("app.log") == LangId::Log && Detect("App.LOG") == LangId::Log);
    CHECK(Detect("app.log.1") == LangId::Log && Detect("app.log.2026-12-25") == LangId::Log);
    CHECK(Detect("app.log.txt") == LangId::Plain && Detect("catalog.xyz") == LangId::Plain);
    CHECK(Detect("build.sh") == LangId::Shell && Detect("a.bash") == LangId::Shell && Detect("a.zsh") == LangId::Shell);
    CHECK(Detect("/home/x/.bashrc") == LangId::Shell && Detect(".zshrc") == LangId::Shell);
    CHECK(Detect("gradlew", "#!/bin/sh\n") == LangId::Shell);
    CHECK(Detect("pre-commit", "#!/usr/bin/env bash\r\n") == LangId::Shell);
    CHECK(Detect("jalan", "#! /usr/bin/env -S LANG=C zsh -f\n") == LangId::Shell);
    CHECK(Detect("skrip", "#!/usr/bin/env -S node --test\n") == LangId::JavaScript);
    CHECK(Detect("skrip", "#!/usr/local/bin/php8.2\n") == LangId::PHP);
    CHECK(Detect("skrip", "#!/usr/bin/perl\n# bash\n") == LangId::Plain);
    CHECK(Detect("skrip", "#!") == LangId::Plain && Detect("skrip", "#!/usr/bin/env") == LangId::Plain);
    const std::string line = "#!/usr/bin/env -S bash -eu -o pipefail\necho";
    const Shebang s = ParseShebang(line.data(), line.size());
    CHECK(s.program == "bash" && s.path.empty() && s.args.size() == 3 && s.args[0] == "-eu");
    CHECK(ParseShebang("#!/bin/sh", 9).path == "/bin/sh");
    CHECK(GetLang(LangId::Shell).family == IndentFamily::Shell);
}

// Style Markdown sebagai huruf: H judul, B tebal, I miring, X tebal+miring, S coret, c `kode`, C blok kode,
// F pagar, L tautan, U url, m penanda, Q kutipan, T tag HTML, # komentar, R garis, K kunci front matter.
static std::string Md(const std::string& text) {
    // Selain sekaligus, warnai juga baris demi baris seperti saat layar digulir: hasilnya harus sama.
    const markdown::Coloured whole = markdown::Colour(text.data(), text.size(), 0, text.size(), 0);
    std::string out;
    std::vector<int> states;
    while (out.size() < text.size()) {
        const size_t nl = text.find('\n', out.size()), end = nl == std::string::npos ? text.size() : nl + 1;
        size_t line = states.size() < 2 ? 0 : states.size() - 2, begin = 0;
        while (line > 0 && !(states[line] & markdown::kBlockStart)) --line;
        for (size_t k = 0; k < line; ++k) begin = text.find('\n', begin) + 1;
        const markdown::Coloured part =
            markdown::Colour(text.data(), text.size(), begin, end, line > 0 ? states[line] : 0);
        states.resize(line);
        states.insert(states.end(), part.states.begin(), part.states.end());
        out = out.substr(0, begin) + part.styles;
    }
    CHECK(out == whole.styles && states == whole.states && out.size() == text.size());
    for (char& c : out) c = " HBIXScCFLUmQT#RK"[static_cast<int>(c)];
    return out;
}

#define CHECK_STYLE(got, want)                                            \
    do {                                                                  \
        const std::string g = (got), w = (want);                          \
        if (g == w) {                                                     \
            ++g_pass;                                                     \
        } else {                                                          \
            ++g_fail;                                                     \
            std::printf("GAGAL baris %d\n  hasil  [%s]\n  mestinya [%s]\n", __LINE__, g.c_str(), w.c_str()); \
        }                                                                 \
    } while (0)

static void TestMarkdown() {
    CHECK_STYLE(Md("# Judul `x`\nteks"), "HHHHHHHHcccH    ");
    CHECK_STYLE(Md("#Bukan\n####### Bukan"), "                    ");
    CHECK_STYLE(Md("Judul\n=====\n"), "HHHHH RRRRRR");
    CHECK_STYLE(Md("Judul\n---\nteks"), "HHHHH RRRR    ");
    CHECK_STYLE(Md("teks\n\n---\n* * *\n"), "      RRRRRRRRRR");
    CHECK_STYLE(Md("a **b** *c* ***d*** ~~e~~ __f__ _g_"), "  BBBBB III XXXXXXX SSSSS BBBBB III");
    CHECK_STYLE(Md("**a *b* c** *x **y***"), "BBBBXXXBBBB IIIXXXXXI");
    CHECK_STYLE(Md("nama_variabel_ini 2 * 3 * 4 **buka saja"), "                                       ");
    CHECK_STYLE(Md("**tebal\nlanjut** biasa"), "BBBBBBBBBBBBBBBB      ");
    CHECK_STYLE(Md("(`x`) dan ``a`b`` `buka"), " ccc      ccccccc      ");
    CHECK_STYLE(Md("\\*bukan\\* `a\\` b"), "          cccc  ");
    CHECK_STYLE(Md("[a `b`](http://x) ![g](y.png)"), "LLLcccLUUUUUUUUUU LLLLUUUUUUU");
    CHECK_STYLE(Md("[![g](a)](b) [x] arr[1]"), "LLLLLUUULUUU           ");
    CHECK_STYLE(Md("[ref]: http://x/y\n[^1]: catatan"), "LLLLLUUUUUUUUUUUU LLLL         ");
    CHECK_STYLE(Md("lihat https://a.b/c(d), <https://x.y> <br/> a<b"), "      LLLLLLLLLLLLLLLL  LLLLLLLLLLLLL TTTTT    ");
    CHECK_STYLE(Md("- satu\n  * [x] dua\n12. tiga\n"), "m        m mmm     mmm      ");
    CHECK_STYLE(Md("pada tahun\n2026. Lalu"), "                     ");
    CHECK_STYLE(Md("> kutip **a**\n"), "m QQQQQQBBBBB ");
    CHECK_STYLE(Md("```bash\n# bukan judul\n```\nteks"), "FFFFFFFFCCCCCCCCCCCCCCFFFF    ");
    CHECK_STYLE(Md("``` bash\n~~~\n\n````\nx"), "FFFFFFFFFCCCCCFFFFF ");
    CHECK_STYLE(Md("- a\n\n  ~~~\n  x\n  ~~~\n- b"), "m    FFFFFFCCCCFFFFFFm  ");
    CHECK_STYLE(Md("teks\n\n    kode\n\n    lagi\n\nteks"), "      CCCCCCCCCCCCCCCCCCC     ");
    CHECK_STYLE(Md("- a\n\n    isi daftar\n"), "m                   ");
    CHECK_STYLE(Md("| a | `b|c` |\n|---|:-:|\n"), "R   R ccccc R RRRRRRRRR ");
    CHECK_STYLE(Md("a <!-- b --> c\n<!-- x\n\n# y --> z\n"), "  ##########   ###############   ");
    CHECK_STYLE(Md("---\ntitle: x\n---\n# a"), "RRRRKKKKK    RRRRHHH");
    CHECK_STYLE(Md("---\n\nteks: a\n"), "RRRR         ");
    CHECK_STYLE(Md("a\r\n# b\r\n"), "   HHHHH");
    CHECK_STYLE(Md("x <tanpa akhir\n[tanpa akhir\n`tanpa"), "                                  ");
    // Ketikan di dokumen besar tidak boleh memicu pencarian penutup berulang-ulang.
    wxStopWatch t;
    std::string many;
    for (int i = 0; i < 20000; ++i) many += "*a `b [c ";
    markdown::Colour(many.data(), many.size(), 0, many.size(), 0);
    CHECK(t.Time() < 1000);
}

// Style log sebagai huruf: d redup, s string, i info, w warning, E error.
static std::string Log(const std::string& text) {
    std::string out(text.size(), '?');
    logfile::Colour(text.data(), text.size(), &out[0]);
    for (char& c : out) c = " dsiwE"[static_cast<int>(c)];
    return out;
}

static void TestLog() {
    CHECK_STYLE(Log("2026-12-25 14:03:11,123 ERROR gagal\n"), "ddddddddddddddddddddddd EEEEE       ");
    CHECK_STYLE(Log("[2026-12-25T14:03:11.123Z] app.INFO: siap"), " dddddddddddddddddddddddd      iiii      ");
    CHECK_STYLE(Log("Dec 25 14:03:11 host sshd[12]: Failed x"), "ddddddddddddddd                EEEEEE  ");
    CHECK_STYLE(Log("[Thu Dec 25 14:03:11 2026] [error] x"), " dddddddddddddddddddddddd   EEEEE   ");
    CHECK_STYLE(Log("1.2.3.4 - - [25/Dec/2026:14:03:11 +0700] \"GET /\""), "             dddddddddddddddddddddddddd  sssssss");
    CHECK_STYLE(Log("WARN a INFO b DEBUG c [warn] d info e"), "wwww   iiii   ddddd    wwww          ");
    CHECK_STYLE(Log("info mulai\nerror: x\nlevel=warning"), "iiii       EEEEE          wwwwwww");
    CHECK_STYLE(Log("tidak ada error di sini, 0 errors"), "                                 ");
    CHECK_STYLE(Log("{\"level\":\"error\",\"msg\":\"x\"}"), " sssssss EEEEEEE sssss sss ");
    CHECK_STYLE(Log("java.lang.NullPointerException: x\n\tat a.B(C.java:1)\n"),
                "EEEEEEEEEEEEEEEEEEEEEEEEEEEEEE    ddddddddddddddddd ");
    CHECK_STYLE(Log("TypeError: x onError isError"), "EEEEEEEEE                   ");
    CHECK_STYLE(Log("[14:03:11] local.ERROR: a.INFO b.C"), " dddddddd        EEEEE    iiii    ");
    CHECK_STYLE(Log("E/flutter ( 12): x\nI/a: b"), "E                  i     ");
    CHECK_STYLE(Log("12-25 14:03:11.123  12  34 W Tag: x"), "dddddddddddddddddd         w       ");
    CHECK_STYLE(Log("\x1b[31mERROR\x1b[0m don't 'a b' x"), "dddddEEEEEdddd       sssss  ");
    CHECK_STYLE(Log("versi 10.20.30 dan 2026-12 lalu 10:5"), "                                    ");
    CHECK_STYLE(Log("\"tanpa akhir\r\n14:03 x"), "              ddddd  ");
}

static void TestIndentDetect() {
    bool tabs = false;
    int w = 0;
    std::string four = "class A {\n    void f() {\n        x();\n    }\n}\n";
    CHECK(indent::Detect(four.data(), four.size(), &tabs, &w) && !tabs && w == 4);
    std::string two = "a:\n  b:\n    c: 1\n  d: 2\n";
    CHECK(indent::Detect(two.data(), two.size(), &tabs, &w) && !tabs && w == 2);
    std::string tab = "def f():\n\tif x:\n\t\treturn 1\n";
    CHECK(indent::Detect(tab.data(), tab.size(), &tabs, &w) && tabs);
    // Skrip shell yang mencampur tab dan spasi: lebar tab-nya terlihat dari isi blok.
    const auto eight = [&w](const std::string& s) { return indent::ShellTabIsEight(s.data(), s.size(), &w); };
    CHECK(eight("if a; then\n    if b; then\n\tc\n    fi\nfi\n") && w == 4);
    CHECK(eight("f ()\n{\n  if a; then\n    if b\n    then\n      for c in d; do\n\te\n      done\n    fi\n  fi\n}\n") && w == 2);
    CHECK(eight("case $1 in\r\n    -a)\r\n\tb\r\n\t;;\r\n    -c | -d)\r\n\te ;;\r\n    *) f\r\nesac\r\n") && w == 4);
    CHECK(!eight(tab) && !eight(two) && !eight(four) && !eight(""));
    CHECK(!eight("f() {\n\ta\n    b\n\tc\n}\n"));                 // tab = 4 kolom: "a" dan "b" sejajar
    CHECK(!eight("f() {\n\tcat <<X\n  -a  teks\n  -b  teks\nX\n}\n"));  // spasi hanya di heredoc
    std::string flat = "a\nb\nc\n";
    CHECK(!indent::Detect(flat.data(), flat.size(), &tabs, &w));
    CHECK(DetectEol("a\r\nb\r\n", 6) == wxSTC_EOL_CRLF);
    CHECK(DetectEol("a\nb\n", 4) == wxSTC_EOL_LF);
}

static BuildPlan Plan(BuildAction a, const wxString& path, LangId lang, const ProjectSettings& ps,
                      const std::string& text = {}, int tunnelPort = 0) {
    static Document doc;
    doc = Document();
    doc.path = path;
    doc.lang = lang;
    BuildRequest r;
    r.action = a;
    r.doc = &doc;
    r.ps = &ps;
    r.text = text;
    r.sqlTunnelPort = tunnelPort;
    return MakeBuildPlan(r);
}

static void TestJavaPlans() {
    // Alat palsu supaya uji tidak bergantung pada Maven/Gradle/Ant terpasang.
    for (const char* k : {"mvn", "gradle", "ant", "javac", "java"}) toolchains::SetOverride(k, g_fakeTool);
    ProjectSettings ps;
    const std::string mainSrc = "package app;\n\npublic class Main { public static void main(String[] a) {} }\n";

    wxString mvnFile = Make("mvnproj/src/main/java/app/Main.java", mainSrc);
    Make("mvnproj/pom.xml", "<project/>");
    BuildPlan p = Plan(BuildAction::Run, mvnFile, LangId::Java, ps, mainSrc);
    CHECK(p.error.empty() && p.label == "Java · Maven" && p.steps.size() == 1);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "exec:java") && Has(p.steps[0].argv, "-Dexec.mainClass=app.Main"));
    CHECK(p.steps.size() == 1 && p.steps[0].cwd.EndsWith("mvnproj"));
    p = Plan(BuildAction::Compile, mvnFile, LangId::Java, ps, mainSrc);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "compile") && !Has(p.steps[0].argv, "exec:java"));

    wxString grFile = Make("grproj/src/main/java/app/Main.java", mainSrc);
    Make("grproj/build.gradle", "plugins { id 'application' }\n");
    Make("grproj/gradlew", "#!/bin/sh\n");  // wrapper tanpa bit executable → dijalankan lewat /bin/sh
    p = Plan(BuildAction::Run, grFile, LangId::Java, ps, mainSrc);
    CHECK(p.error.empty() && p.label == "Java · Gradle" && p.steps.size() == 1);
#ifndef __WXMSW__
    CHECK(p.steps.size() == 1 && p.steps[0].argv[0] == "/bin/sh" && p.steps[0].argv[1].EndsWith("gradlew") &&
          Has(p.steps[0].argv, "run"));
#else
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "run"));  // gradlew.bat tidak ada → gradle dari Settings
#endif
    p = Plan(BuildAction::Compile, grFile, LangId::Java, ps, mainSrc);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "classes"));

    wxString antFile = Make("antproj/src/Main.java", "public class Main {}\n");
    Make("antproj/build.xml", "<project default=\"jar\"><target name=\"compile\"/><target name=\"run\" depends=\"compile\"/></project>");
    p = Plan(BuildAction::CompileRun, antFile, LangId::Java, ps, "public class Main {}\n");
    CHECK(p.error.empty() && p.label == "Java · Ant" && p.steps.size() == 1);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "-emacs") && Has(p.steps[0].argv, "compile") && Has(p.steps[0].argv, "run"));
    Make("antnorun/build.xml", "<project><target name=\"build\"/></project>");
    wxString antNoRun = Make("antnorun/A.java", "class A {}\n");
    p = Plan(BuildAction::Run, antNoRun, LangId::Java, ps, "class A {}\n");
    CHECK(!p.error.empty() && p.error.Contains("run"));
    p = Plan(BuildAction::Compile, antNoRun, LangId::Java, ps, "class A {}\n");
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "build"));

    wxString loose = Make("loose/src/app/Hello.java", "package app;\npublic class Hello {}\n");
    p = Plan(BuildAction::CompileRun, loose, LangId::Java, ps, "package app;\npublic class Hello {}\n");
    CHECK(p.error.empty() && p.label == "Java · javac" && p.steps.size() == 2);
    CHECK(p.steps.size() == 2 && Has(p.steps[0].argv, "-sourcepath") && p.steps[0].argv[p.steps[0].argv.size() - 2].EndsWith("loose" + kSep + "src"));
    CHECK(p.steps.size() == 2 && p.steps[1].argv.Last() == "app.Hello");

    // Run (tanpa Compile) tetap mengompilasi walau Hello.class lebih baru dari file aktif:
    // file lain (mis. Helper.java) bisa berubah tanpa menyentuh Hello.java.
    if (p.steps.size() == 2) {
        const int d = p.steps[0].argv.Index("-d");
        CHECK(d != wxNOT_FOUND);
        if (d != wxNOT_FOUND) {
            const wxString cls = p.steps[0].argv[d + 1] + kSep + "app" + kSep + "Hello.class";
            wxFileName::Mkdir(wxFileName(cls).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
            wxFile(cls, wxFile::write).Write("x", 1);
            const wxDateTime future = wxDateTime::Now() + wxTimeSpan::Hours(1);
            wxFileName(cls).SetTimes(&future, &future, nullptr);
            BuildPlan run = Plan(BuildAction::Run, loose, LangId::Java, ps, "package app;\npublic class Hello {}\n");
            CHECK(run.steps.size() == 2 && run.steps[0].argv.Index("-sourcepath") != wxNOT_FOUND);
            wxRemoveFile(cls);
        }
    }

    ProjectSettings forced;
    forced.javaTool = JavaTool::Maven;
    p = Plan(BuildAction::Run, loose, LangId::Java, forced, "package app;\npublic class Hello {}\n");
    CHECK(!p.error.empty() && p.error.Contains("pom.xml"));
    forced.javaTool = JavaTool::Javac;
    p = Plan(BuildAction::Run, mvnFile, LangId::Java, forced, mainSrc);
    CHECK(p.label == "Java · javac");
}

static void TestOtherPlans() {
    ProjectSettings ps;
    toolchains::SetOverride("python", g_fakeTool);
    toolchains::SetOverride("node", g_fakeTool);
    toolchains::SetOverride("php", g_fakeTool);
    toolchains::SetOverride("rustc", g_fakeTool);
    wxString py = Make("py/hello.py", "print(1)\n");
    BuildPlan p = Plan(BuildAction::Run, py, LangId::Python, ps);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "-u") && p.steps[0].argv.Last() == py);
    p = Plan(BuildAction::CompileRun, py, LangId::Python, ps);
    CHECK(p.steps.size() == 2 && Has(p.steps[0].argv, "py_compile"));
    wxString js = Make("js/app.js", "console.log(1)\n");
    p = Plan(BuildAction::Compile, js, LangId::JavaScript, ps);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "--check"));
    wxString php = Make("php/index.php", "<?php echo 1;\n");
    p = Plan(BuildAction::Serve, php, LangId::PHP, ps);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "-S") && p.steps[0].openUrlAfterStart.EndsWith("/index.php"));
    wxString rs = Make("rs/main.rs", "fn main(){}\n");
    p = Plan(BuildAction::Run, rs, LangId::Rust, ps);
    CHECK(p.label == "Rust · rustc" && p.steps.size() == 2 && Has(p.steps[0].argv, "2024"));
    if (p.steps.size() == 2) {  // binary lebih baru dari main.rs tetap dikompilasi ulang (mod lain bisa berubah)
        const int o = p.steps[0].argv.Index("-o");
        CHECK(o != wxNOT_FOUND);
        if (o != wxNOT_FOUND) {
            const wxString bin = p.steps[0].argv[o + 1];
            wxFile(bin, wxFile::write).Write("x", 1);
            const wxDateTime future = wxDateTime::Now() + wxTimeSpan::Hours(1);
            wxFileName(bin).SetTimes(&future, &future, nullptr);
            CHECK(Plan(BuildAction::Run, rs, LangId::Rust, ps).steps.size() == 2);
            wxRemoveFile(bin);
        }
    }
    wxString html = Make("web/index.html", "<p>x</p>\n");
    p = Plan(BuildAction::Run, html, LangId::HTML, ps);
    CHECK(p.openUrl.StartsWith("file:"));
    p = Plan(BuildAction::Run, Make("q/a.sql", "select 1;"), LangId::MySQL, ps, "select 1;");
    CHECK(p.needSqlConnection);
    p = Plan(BuildAction::Run, Make("d/data.json", "{}"), LangId::JSON, ps, "{}");
    CHECK(p.checkJson);
    p = Plan(BuildAction::Run, Make("d/c.yaml", "a: 1"), LangId::YAML, ps, "a: 1");
    CHECK(p.checkYaml);
    p = Plan(BuildAction::RunSelection, py, LangId::Python, ps);
    CHECK(!p.error.empty());
    p = Plan(BuildAction::Run, Make("d/README.md", "# a\n"), LangId::Markdown, ps, "# a\n");
    CHECK(p.error.Contains("Markdown") && p.steps.empty());

    // Shell: F9 = cek sintaks, F10 = jalankan dengan shell & opsi dari baris "#!".
    toolchains::SetOverride("bash", g_fakeTool);
    const std::string sh = "#!/usr/bin/env -S bash -eu\necho a\n";
    const wxString script = Make("sh/a b.sh", sh);
    wxString shown = script;
#ifdef __WXMSW__
    shown.Replace("\\", "/");
#endif
    p = Plan(BuildAction::CompileRun, script, LangId::Shell, ps, sh);
    CHECK(p.error.empty() && p.label == "Shell · bash" && p.steps.size() == 2);
    if (p.steps.size() == 2) {
        CHECK(p.steps[0].argv.size() == 3 && p.steps[0].argv[0] == g_fakeTool && p.steps[0].argv[1] == "-n");
        CHECK(p.steps[1].argv.size() == 3 && p.steps[1].argv[1] == "-eu" && p.steps[1].argv[2] == shown);
        CHECK(p.steps[1].errCtx.script == shown.utf8_string() && p.steps[1].env["TERM"] == "xterm-256color");
    }
    p = Plan(BuildAction::Compile, script, LangId::Shell, ps, "echo a\n");
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "-n"));
#ifndef __WXMSW__
    CHECK(Plan(BuildAction::Run, script, LangId::Shell, ps, "echo a\r\necho b\r\n").error.Contains("CRLF"));
    p = Plan(BuildAction::Run, script, LangId::Shell, ps, "#!/bin/sh\necho a\n");
    CHECK(p.steps.size() == 1 && p.steps[0].argv[0] == "/bin/sh" && p.label.EndsWith(" sh"));
#endif

    // Flutter: pubspec.yaml dengan sdk: flutter
    toolchains::SetOverride("flutter", g_fakeTool);
    toolchains::SetOverride("dart", g_fakeTool);
    Make("flutterapp/pubspec.yaml", "name: app\ndependencies:\n  flutter:\n    sdk: flutter\n");
    wxString fmain = Make("flutterapp/lib/main.dart", "void main() {}\n");
    p = Plan(BuildAction::Run, fmain, LangId::Dart, ps, "void main() {}\n");
    CHECK(p.error.empty() && p.label == "Flutter" && p.steps.size() == 1);
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "run") && Has(p.steps[0].argv, "-d") &&
          !Has(p.steps[0].argv, "-t") && p.steps[0].cwd.EndsWith("flutterapp"));
    p = Plan(BuildAction::Compile, fmain, LangId::Dart, ps, "void main() {}\n");
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "analyze"));
    wxString fother = Make("flutterapp/lib/demo.dart", "void main() => runApp(Demo());\n");
    ProjectSettings chrome;
    chrome.flutterDevice = "chrome";
    p = Plan(BuildAction::Run, fother, LangId::Dart, chrome, "void main() => runApp(Demo());\n");
    CHECK(p.steps.size() == 1 && Has(p.steps[0].argv, "chrome") && Has(p.steps[0].argv, "-t"));
    // Dart biasa (tanpa pubspec Flutter)
    wxString dfile = Make("dartcli/bin/hello.dart", "void main() => print(1);\n");
    p = Plan(BuildAction::CompileRun, dfile, LangId::Dart, ps, "void main() => print(1);\n");
    CHECK(p.error.empty() && p.label == "Dart" && p.steps.size() == 2 && Has(p.steps[1].argv, "run"));
}

static void TestJsonAndSse() {
    CHECK(json::Validate("{\"a\": [1, 2, true]}", false).ok);
    json::Check c = json::Validate("{\n  \"a\": 1,\n  \"b\": }\n", false);
    CHECK(!c.ok && c.pos > 0);
    CHECK(!json::Validate("{\"a\": 1, // c\n}", false).ok);
    CHECK(json::Validate("{\"a\": 1, // c\n}", true).ok);

    SseParser sse;
    std::vector<std::pair<std::string, std::string>> got;
    sse.onEvent = [&](const std::string& e, const std::string& d) { got.push_back({e, d}); };
    const std::string stream =
        "event: content_block_delta\ndata: {\"delta\":{\"text\":\"Ha\"}}\n\n: ping\n\ndata: {\"x\":1}\r\n\r\ndata: [DONE]\n\n";
    for (size_t i = 0; i < stream.size(); i += 7) sse.Feed(stream.data() + i, std::min<size_t>(7, stream.size() - i));
    sse.Finish();
    CHECK(got.size() == 3);
    CHECK(got.size() == 3 && got[0].first == "content_block_delta" && got[0].second.find("Ha") != std::string::npos);
    CHECK(got.size() == 3 && got[1].first.empty() && got[1].second == "{\"x\":1}");
    CHECK(got.size() == 3 && got[2].second == "[DONE]");
    json::Doc d(std::string("{\"delta\":{\"type\":\"text_delta\",\"text\":\"Halo\"}}"));
    CHECK(json::Str(d.Root(), "/delta/text") == "Halo");
}

static void TestFileIO() {
    LoadedFile lf;
    wxString err;
    // UTF-16 normal terbaca; yang rusak/terpotong (byte ganjil) ditolak — dulu terbuka
    // kosong tanpa error, lalu Save menghapus isinya.
    const std::string le = std::string("\xFF\xFE", 2) + std::string("h\0i\0", 4);
    CHECK(ReadTextFile(Make("enc/ok16le.txt", le), &lf, &err) && lf.utf8 == "hi" && lf.enc == Encoding::Utf16LE);
    err.clear();
    CHECK(!ReadTextFile(Make("enc/cut16le.txt", le + "x"), &lf, &err) && !err.empty());
    const std::string be = std::string("\xFE\xFF", 2) + std::string("\0h\0i", 4);
    CHECK(ReadTextFile(Make("enc/ok16be.txt", be), &lf, &err) && lf.utf8 == "hi" && lf.enc == Encoding::Utf16BE);
    err.clear();
    CHECK(!ReadTextFile(Make("enc/cut16be.txt", be.substr(0, 5)), &lf, &err) && !err.empty());
    CHECK(ReadTextFile(Make("enc/bom16.txt", std::string("\xFF\xFE", 2)), &lf, &err) && lf.utf8.empty());  // hanya BOM
    // Surrogate tanpa pasangan (U+D800 lalu 'a') juga rusak: ditolak, bukan terbuka kosong.
    err.clear();
    CHECK(!ReadTextFile(Make("enc/lone16.txt", std::string("\xFF\xFE\x00\xD8" "a\0", 6)), &lf, &err) && !err.empty());
    err.clear();
    CHECK(!ReadTextFile(Make("enc/lowonly16.txt", std::string("\xFF\xFE" "a\0\x00\xDC", 6)), &lf, &err) && !err.empty());
    err.clear();
    CHECK(!ReadTextFile(Make("enc/hiend16.txt", std::string("\xFE\xFF\x00" "a\xD8\x3D", 6)), &lf, &err) && !err.empty());
    // Pasangan surrogate yang sah (😀 = D83D DE00) tetap terbaca, LE maupun BE.
    CHECK(ReadTextFile(Make("enc/emoji16le.txt", std::string("\xFF\xFE\x3D\xD8\x00\xDE", 6)), &lf, &err) &&
          lf.utf8 == "\xF0\x9F\x98\x80");
    CHECK(ReadTextFile(Make("enc/emoji16be.txt", std::string("\xFE\xFF\xD8\x3D\xDE\x00", 6)), &lf, &err) &&
          lf.utf8 == "\xF0\x9F\x98\x80");

#ifndef __WXMSW__
    // Simpan lewat symlink: tulis ke file aslinya, symlink tetap symlink.
    const wxString real = Make("link/asli.txt", "lama\n");
    const wxString link = g_tmp + "/link/link.txt";
    CHECK(symlink(real.fn_str(), link.fn_str()) == 0);
    CHECK(WriteTextFile(link, "baru\n", 5, Encoding::Utf8, &err));
    struct stat st;
    CHECK(lstat(link.fn_str(), &st) == 0 && S_ISLNK(st.st_mode));
    CHECK(ReadTextFile(real, &lf, &err) && lf.utf8 == "baru\n");
    CHECK(WriteTextFile(link, "lagi\n", 5, Encoding::Utf8, &err) && ReadTextFile(real, &lf, &err) && lf.utf8 == "lagi\n");
#endif
}

// Pipe tiruan: tiap "tick" pembaca hanya menguras `budget` byte — seperti mysql yang
// lambat membaca. Saat budget habis Write() menulis 0 byte tanpa error (EAGAIN).
class ThrottledPipe : public wxOutputStream {
public:
    ThrottledPipe(std::string* sink, size_t* budget, bool* broken) : m_sink(sink), m_budget(budget), m_broken(broken) {}

protected:
    size_t OnSysWrite(const void* buf, size_t n) override {
        if (*m_broken) {
            m_lasterror = wxSTREAM_WRITE_ERROR;
            return 0;
        }
        const size_t k = std::min(n, *m_budget);
        m_sink->append(static_cast<const char*>(buf), k);
        *m_budget -= k;
        return k;
    }

private:
    std::string* m_sink;
    size_t* m_budget;
    bool* m_broken;
};

static void TestStdinFeeder() {
    std::string data;
    for (int i = 0; i < 5000; ++i) data += "INSERT INTO t VALUES (" + std::to_string(i) + ", 'baris uji panjang');\n";
    CHECK(data.size() > 200000);
    std::string got;
    size_t budget = 0;
    bool broken = false;
    wxProcess proc;  // tidak dijalankan; hanya wadah stream stdin
    proc.SetPipeStreams(nullptr, new ThrottledPipe(&got, &budget, &broken), nullptr);
    StdinFeeder f;
    f.Queue(data);
    f.CloseWhenDrained();
    f.Pump(&proc);  // pipe penuh: tidak ada yang hilang, tidak ada yang dilewati
    CHECK(got.empty() && f.Pending() == data.size() && proc.GetOutputStream() != nullptr);
    int ticks = 0;
    while (proc.GetOutputStream() && ticks < 1000) {
        budget = 65536;
        f.Pump(&proc);
        ++ticks;
    }
    CHECK(got == data);  // dulu: hanya 65.536 byte yang sampai
    CHECK(f.Pending() == 0 && !f.Failed() && ticks >= 4);
    CHECK(proc.GetOutputStream() == nullptr);  // stdin ditutup setelah semuanya terkirim

    // Pembaca keluar lebih dulu (EPIPE) → gagal, sisa data tercatat.
    std::string got2;
    size_t budget2 = 1000;
    bool broken2 = false;
    wxProcess proc2;
    proc2.SetPipeStreams(nullptr, new ThrottledPipe(&got2, &budget2, &broken2), nullptr);
    StdinFeeder g;
    g.Queue(data);
    g.CloseWhenDrained();
    g.Pump(&proc2);
    broken2 = true;
    g.Pump(&proc2);
    CHECK(g.Failed() && g.Pending() == data.size() - 1000 && got2.size() == 1000);
}

static void TestAuthStatus() {
    wxString d;
    CHECK(auth::ParseStatus(AiProvider::Claude, 0, "{\"loggedIn\": true, \"authMethod\": \"claude.ai\"}", &d) ==
              auth::LoggedIn && d == "claude.ai");
    CHECK(auth::ParseStatus(AiProvider::Claude, 1, "{\"loggedIn\": false}\n", &d) == auth::LoggedOut);
    CHECK(auth::ParseStatus(AiProvider::Claude, 1, "error: unknown option '--json'\n", &d) == auth::Unknown);
    CHECK(auth::ParseStatus(AiProvider::OpenAI, 0, "Logged in using ChatGPT\n", &d) == auth::LoggedIn && d == "ChatGPT");
    CHECK(auth::ParseStatus(AiProvider::OpenAI, 1, "Not logged in\n", &d) == auth::LoggedOut);
    CHECK(auth::ParseStatus(AiProvider::OpenAI, 0, "Logged in using an API key - sk-proj-***ABCD\n", &d) ==
              auth::LoggedIn && d == "API key");  // key yang disamarkan pun tidak ikut ditampilkan
    CHECK(auth::ParseStatus(AiProvider::OpenAI, 2, "error: unrecognized subcommand 'status'\n", &d) == auth::Unknown);
    CHECK(auth::ParseStatus(AiProvider::Gemini, 0, "", &d) == auth::Unknown);
    const wxString pad(wxUniChar('a'), 40);
    CHECK(auth::LooksLikeApiKey(AiProvider::Claude, "sk-ant-api03-" + pad));
    CHECK(auth::LooksLikeApiKey(AiProvider::Claude, "  sk-ant-api03-" + pad + "\n"));  // spasi/newline di tepi
    CHECK(!auth::LooksLikeApiKey(AiProvider::OpenAI, "sk-ant-api03-" + pad));
    CHECK(auth::LooksLikeApiKey(AiProvider::OpenAI, "sk-proj-" + pad));
    CHECK(auth::LooksLikeApiKey(AiProvider::Gemini, "AIza" + wxString(wxUniChar('c'), 35)));
    CHECK(!auth::LooksLikeApiKey(AiProvider::Claude, "sk-ant-api03 ini kalimat biasa, bukan key sama sekali"));
    CHECK(!auth::LooksLikeApiKey(AiProvider::Gemini, "AIza-pendek"));
    CHECK(!auth::LooksLikeApiKey(AiProvider::OpenAI, "def main():\n    print('sk-" + pad + "')"));
}

static bool Has(const BuildStep& s, const wxString& arg) { return s.argv.Index(arg) != wxNOT_FOUND; }

static void TestSqlSslTunnel() {
    toolchains::SetOverride("mysql", g_fakeTool);
    toolchains::SetOverride("psql", g_fakeTool);
    ProjectSettings ps;  // proyek global; config uji terisolasi (TURBOIDE_CONFIG_DIR)
    ps.mysql = {"db.internal", "3306", "app", "toko"};
    ps.mysql.ssl = SslMode::VerifyIdentity;
    ps.mysql.sslCa = "/k/ca.pem";
    ps.mysql.sslCert = "/k/client-cert.pem";
    ps.mysql.sslKey = "/k/client-key.pem";
    const wxString sql = Make("sql/q.sql", "select 1;\n");

    // Klien MySQL (Oracle): --ssl-mode; database tetap argumen terakhir.
    toolchains::SetMariaDbClient(g_fakeTool, false);
    BuildPlan p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;");
    CHECK(p.error.empty() && p.steps.size() == 1);
    if (p.steps.size() == 1) {
        const BuildStep& st = p.steps[0];
        CHECK(Has(st, "--ssl-mode=VERIFY_IDENTITY") && Has(st, "--ssl-ca=/k/ca.pem") &&
              Has(st, "--ssl-cert=/k/client-cert.pem") && Has(st, "--ssl-key=/k/client-key.pem"));
        CHECK(!Has(st, "--ssl") && Has(st, "db.internal") && st.argv.Last() == "toko" && p.note.empty());
    }
    // Lewat tunnel: 127.0.0.1:<port lokal>, verifikasi nama host turun jadi verifikasi CA (+ catatan).
    ps.mysql.ssh = true;
    p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;", 54321);
    CHECK(p.steps.size() == 1 && Has(p.steps[0], "127.0.0.1") && Has(p.steps[0], "54321") &&
          !Has(p.steps[0], "db.internal") && Has(p.steps[0], "--ssl-mode=VERIFY_CA") && !p.note.empty());
    ps.mysql.ssh = false;
    // Klien MariaDB: --ssl + --ssl-verify-server-cert; "Wajib" = tanpa verifikasi.
    toolchains::SetMariaDbClient(g_fakeTool, true);
    ps.mysql.ssl = SslMode::VerifyCa;
    p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;");
    CHECK(p.steps.size() == 1 && Has(p.steps[0], "--ssl") && Has(p.steps[0], "--ssl-verify-server-cert") &&
          !Has(p.steps[0], "--ssl-mode=VERIFY_CA"));
    ps.mysql.ssl = SslMode::Required;
    p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;");
    CHECK(p.steps.size() == 1 && Has(p.steps[0], "--skip-ssl-verify-server-cert"));
    ps.mysql.ssl = SslMode::VerifyIdentity;  // MariaDB + tunnel: verifikasi dilewati, dengan catatan
    ps.mysql.ssh = true;
    p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;", 40000);
    CHECK(p.steps.size() == 1 && Has(p.steps[0], "--skip-ssl-verify-server-cert") && !p.note.empty());
    ps.mysql.ssh = false;
    ps.mysql.ssl = SslMode::Off;
    p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;");
    CHECK(p.steps.size() == 1 && !Has(p.steps[0], "--ssl") && !Has(p.steps[0], "--skip-ssl-verify-server-cert"));
    // SSH aktif tapi tunnel belum dibuka → jangan sampai tersambung langsung ke host database.
    ps.mysql.ssh = true;
    p = Plan(BuildAction::Run, sql, LangId::MySQL, ps, "select 1;");
    CHECK(p.steps.empty() && !p.error.empty());
    ps.mysql.ssh = false;

    // PostgreSQL: SSL lewat variabel libpq; lewat tunnel tersambung ke hostaddr 127.0.0.1
    // tetapi sertifikat tetap dicocokkan dengan nama host asli.
    ps.pg = {"pg.internal", "5432", "app", "toko"};
    ps.pg.ssl = SslMode::VerifyIdentity;
    ps.pg.sslCa = "/k/root.crt";
    ps.pg.ssh = true;
    p = Plan(BuildAction::Run, sql, LangId::PostgreSQL, ps, "select 1;", 45678);
    CHECK(p.steps.size() == 1);
    if (p.steps.size() == 1) {
        BuildStep& st = p.steps[0];
        CHECK(st.env["PGSSLMODE"] == "verify-full" && st.env["PGSSLROOTCERT"] == "/k/root.crt");
        CHECK(st.env["PGHOSTADDR"] == "127.0.0.1" && Has(st, "pg.internal") && Has(st, "45678"));
    }

    // Argumen ssh: -L ke port lokal, port/key/user, "--" sebelum host; IPv6 dikurung.
    TunnelSpec t;
    t.sshHost = "bastion.example.com";
    t.sshPort = "2222";
    t.sshUser = "deploy";
    t.sshKey = "/k/id_ed25519";
    t.dbHost = "10.0.0.5";
    t.dbPort = "3306";
    wxArrayString a = SshTunnels::Argv("ssh", t, 50001);
    CHECK(a.Index("-N") != wxNOT_FOUND && a.Index("ExitOnForwardFailure=yes") != wxNOT_FOUND);
    CHECK(a.Index("127.0.0.1:50001:10.0.0.5:3306") != wxNOT_FOUND && a.Index("2222") != wxNOT_FOUND);
    CHECK(a.Index("/k/id_ed25519") != wxNOT_FOUND && a.Index("IdentitiesOnly=yes") != wxNOT_FOUND);
    CHECK(a.Index("deploy") != wxNOT_FOUND && a[a.size() - 2] == "--" && a.Last() == "bastion.example.com");
    t.dbHost = "::1";
    t.sshKey.clear();
    a = SshTunnels::Argv("ssh", t, 50002);
    CHECK(a.Index("127.0.0.1:50002:[::1]:3306") != wxNOT_FOUND && a.Index("-i") == wxNOT_FOUND);
    CHECK(t.Label() == "deploy@bastion.example.com:2222 → ::1:3306");

    // Pengaturan baru tersimpan & terbaca kembali.
    ps.mysql.ssl = SslMode::VerifyCa;
    ps.mysql.ssh = true;
    ps.mysql.sshHost = "bastion.example.com";
    ps.mysql.sshUser = "deploy";
    ps.mysql.sshKey = "/k/id_ed25519";
    ps.Save();
    const ProjectSettings back = ProjectSettings::Load(wxEmptyString);
    CHECK(back.mysql.ssl == SslMode::VerifyCa && back.mysql.sslCa == "/k/ca.pem" && back.mysql.ssh &&
          back.mysql.sshHost == "bastion.example.com" && back.mysql.sshPort == "22" && back.mysql.sshKey == "/k/id_ed25519");
    CHECK(back.pg.ssl == SslMode::VerifyIdentity && back.pg.ssh);
}

static void TestGitParsers() {
    // git status --porcelain=v1 -z: rename = "R  baru\0lama\0", folder untracked diakhiri "/".
    const std::string st(" M a.txt\0?? dir baru/\0R  baru.txt\0lama.txt\0UU konflik.txt\0 D hapus.txt\0A  tambah.txt\0", 76);
    const std::vector<git::Change> ch = git::ParseStatusZ(st);
    CHECK(ch.size() == 6);
    if (ch.size() == 6) {
        CHECK(ch[0].path == "a.txt" && ch[0].Label() == "ubah");
        CHECK(ch[1].path == "dir baru/" && ch[1].Untracked() && ch[1].Label() == "baru");
        CHECK(ch[2].path == "baru.txt" && ch[2].orig == "lama.txt" && ch[2].Label() == "rename");
        CHECK(ch[3].Conflict() && ch[3].Label() == "conflict");
        CHECK(ch[4].Label() == "hapus" && ch[5].Label() == "baru");
    }
    CHECK(git::ParseStatusZ("").empty());

    const std::string refs =
        "refs/heads/main\t*\torigin/main\n"
        "refs/heads/fitur/x\t \t\n"
        "refs/remotes/origin/HEAD\t \t\n"
        "refs/remotes/origin/main\t \t\n"
        "refs/remotes/origin/fitur/x\t \t\n"
        "refs/remotes/origin/lain\t \t\n";
    const std::vector<git::Branch> br = git::ParseRefs(refs);
    CHECK(br.size() == 5);  // origin/HEAD dilewati
    CHECK(!br.empty() && br[0].name == "main" && br[0].current && br[0].upstream == "origin/main" && !br[0].remote);
    const std::vector<git::Branch> ro = git::RemoteOnly(br);
    CHECK(ro.size() == 1 && ro[0].name == "origin/lain" && ro[0].remote);

    // git log --graph: baris commit (kolom dipisah \x1f) dan baris grafik saja.
    const std::string glog = "*\x1f" "a1b2c3d\x1f" "HEAD -> main, origin/main\x1f" "Tambah fitur\x1f" "Budi\x1f" "2 hours ago\n"
                             "| * \x1f" "e4f5a6b\x1f" "fitur\x1f" "Form login\x1f" "Ani\x1f" "1 hour ago\n"
                             "|/  \n"
                             "*\x1f" "0011223\x1f\x1f" "Awal\x1f" "Budi\x1f" "3 days ago\n";
    const std::vector<git::LogLine> gl = git::ParseGraphLog(glog);
    CHECK(gl.size() == 4);
    if (gl.size() == 4) {
        CHECK(gl[0].graph == "*" && gl[0].hash == "a1b2c3d" && gl[0].refs == "HEAD -> main, origin/main" &&
              gl[0].subject == "Tambah fitur" && gl[0].author == "Budi" && gl[0].when == "2 hours ago");
        CHECK(gl[1].graph == "| * " && gl[1].hash == "e4f5a6b" && gl[1].refs == "fitur");
        CHECK(gl[2].hash.empty() && gl[2].graph == "|/  ");
        CHECK(gl[3].refs.empty() && gl[3].subject == "Awal");
    }
    CHECK(git::PrettyGraph("| * ") == wxString::FromUTF8("\xE2\x94\x82 \xE2\x97\x8F "));
    const std::vector<git::RefLogLine> rl =
        git::ParseReflog("a1b2c3d\x1f" "checkout: moving from main to fitur\x1f" "HEAD@{2 hours ago}\n");
    CHECK(rl.size() == 1 && !rl.empty() && rl[0].hash == "a1b2c3d" &&
          rl[0].action == "checkout: moving from main to fitur" && rl[0].when == "2 hours ago");

    CHECK(git::RepoNameFromUrl("https://github.com/yindjin/turboIDE.git") == "turboIDE");
    CHECK(git::RepoNameFromUrl("git@gitlab.com:grup/sub/proyek.git") == "proyek");
    CHECK(git::RepoNameFromUrl("https://gitlab.example.com/a/b/repo/") == "repo");
    CHECK(git::RepoNameFromUrl("  C:\\repos\\lokal.git ") == "lokal");

    // Repo & branch dibaca langsung dari .git (tanpa proses), termasuk worktree (.git = berkas).
    Make("fakerepo/.git/HEAD", "ref: refs/heads/fitur/x\n");
    Make("fakerepo/src/deep/f.txt", "x");
    CHECK(git::FindRoot(g_tmp + "/fakerepo/src/deep") == Norm(g_tmp + "/fakerepo"));
    CHECK(git::ReadHead(g_tmp + "/fakerepo").branch == "fitur/x");
    Make("fakerepo/.git/worktrees/wt/HEAD", "0123456789abcdef0123456789abcdef01234567\n");
    Make("wt/.git", "gitdir: ../fakerepo/.git/worktrees/wt\n");
    const git::Head wt = git::ReadHead(git::FindRoot(g_tmp + "/wt"));
    CHECK(wt.ok && wt.branch.empty() && wt.Label() == "(detached 0123456)");
    CHECK(git::FindRoot(g_tmp + "/bukan-repo-" + wxString::Format("%d", 7)).empty() ||
          !git::FindRoot(g_tmp + "/bukan-repo-7").StartsWith(g_tmp + "/bukan"));

    Make("conf/c.txt", "satu\ndua\n<<<<<<< HEAD\nx\n=======\ny\n>>>>>>> origin/main\n");
    CHECK(git::FirstConflictLine(g_tmp + "/conf/c.txt") == 3);
    CHECK(git::FirstConflictLine(g_tmp + "/conf/tidak-ada.txt") == 0);
    Make("conf/bersih.txt", "tanpa conflict\n");
    CHECK(git::FirstConflictLine(g_tmp + "/conf/bersih.txt") == 0);

    // Rencana perintah: argumen eksplisit, pesan & daftar file lewat file sementara.
    const std::map<wxString, wxString> env = git::Env();
    CHECK(env.at("GIT_TERMINAL_PROMPT") == "0" && env.at("GIT_CONFIG_COUNT") == "1" &&
          env.at("GIT_CONFIG_KEY_0") == "core.quotePath");
    std::vector<BuildStep> pl = git::PlanInit(g_tmp, "main", "https://github.com/u/r.git");
    CHECK(pl.size() == 2 && Has(pl[0], "init") && pl[0].env["GIT_CONFIG_COUNT"] == "2" &&
          pl[0].env["GIT_CONFIG_VALUE_1"] == "main");
    CHECK(pl.size() == 2 && Has(pl[1], "remote") && Has(pl[1], "--") && pl[1].argv.Last() == "https://github.com/u/r.git");
    pl = git::PlanCommit(g_tmp, {}, "pesan");
    CHECK(pl.size() == 2 && Has(pl[0], "-A") && Has(pl[1], "-F") && pl[1].tempFiles.size() == 1);
    for (const wxString& f : pl[1].tempFiles) wxRemoveFile(f);
    pl = git::PlanCommit(g_tmp, {"a b.txt", "x[1].txt"}, "pesan");
    CHECK(pl.size() == 2 && Has(pl[0], "--pathspec-file-nul") && Has(pl[1], "--pathspec-file-nul") &&
          pl[1].tempFiles.size() == 2);
    if (pl.size() == 2 && pl[1].tempFiles.size() == 2) {
        wxFile f(pl[1].tempFiles[1]);
        std::string list(64, '\0');
        list.resize(static_cast<size_t>(std::max<long long>(0, f.Read(&list[0], list.size()))));
        CHECK(list == std::string("a b.txt\0x[1].txt\0", 17));
    }
    for (const wxString& f : pl[1].tempFiles) wxRemoveFile(f);
    pl = git::PlanPush(g_tmp, "origin", "main", true);
    CHECK(pl.size() == 1 && Has(pl[0], "-u") && Has(pl[0], "origin") && pl[0].argv.Last() == "main");
    CHECK(git::PlanPush(g_tmp, "", "", false)[0].argv.Last() == "push");
    CHECK(Has(git::PlanPull(g_tmp, true)[0], "--no-rebase") && !Has(git::PlanPull(g_tmp, false)[0], "--no-rebase"));
    CHECK(Has(git::PlanSwitch(g_tmp, "x", git::SwitchKind::Create)[0], "-c"));
    CHECK(Has(git::PlanSwitch(g_tmp, "origin/x", git::SwitchKind::TrackRemote)[0], "--track"));
    pl = git::PlanClone("https://github.com/u/r.git", g_tmp + "/klon/r");
    CHECK(pl.size() == 1 && Has(pl[0], "--") && pl[0].cwd == Norm(g_tmp + "/klon"));
}

// Jalankan langkah rencana git secara sinkron (seperti Runner, tanpa UI).
static bool RunGitSteps(const std::vector<BuildStep>& steps, bool echoFailure = true) {
    for (const BuildStep& s : steps) {
        wxExecuteEnv xenv;
        xenv.cwd = s.cwd;
        xenv.env = shellenv::ChildEnv(s.env);
        auto* proc = new wxProcess;
        proc->Redirect();
        const long rc = ExecArgv(s.argv, wxEXEC_SYNC | wxEXEC_NOEVENTS, proc, &xenv);
        std::string out;
        for (wxInputStream* in : {proc->GetInputStream(), proc->GetErrorStream()}) {
            char buf[4096];
            while (in) {
                in->Read(buf, sizeof buf);
                if (!in->LastRead()) break;
                out.append(buf, in->LastRead());
            }
        }
        delete proc;
        for (const wxString& f : s.tempFiles) wxRemoveFile(f);
        if (rc != 0) {
            if (echoFailure) std::printf("  [git gagal: %s] %s\n", s.title.utf8_string().c_str(), out.c_str());
            return false;
        }
    }
    return true;
}

static std::string GitOut(const wxString& root, const std::vector<wxString>& args) {
    std::string out;
    git::Query(root, args, &out);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

static void TestGitIntegration() {
    if (git::Exe().empty()) {
        std::printf("(git tidak terpasang — uji integrasi git dilewati)\n");
        return;
    }
    // Isolasi dari konfigurasi git pengguna (mis. commit.gpgsign, autocrlf, credential helper).
    const wxString cfg = Make("gitcfg/global", "");
    const char* vars[] = {"GIT_CONFIG_GLOBAL", "GIT_CONFIG_NOSYSTEM", "GIT_AUTHOR_NAME", "GIT_AUTHOR_EMAIL",
                          "GIT_COMMITTER_NAME", "GIT_COMMITTER_EMAIL"};
    const wxString vals[] = {cfg, "1", "Uji", "uji@example.com", "Uji", "uji@example.com"};
    for (int i = 0; i < 6; ++i) wxSetEnv(vars[i], vals[i]);

    const wxString base = g_tmp + "/git";
    const wxString remote = base + "/remote.git", a = base + "/a", b = base + "/b";
    wxFileName::Mkdir(a, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    CHECK(git::Query(base, {"init", "--bare", "-q", "--initial-branch=main", remote}) == 0);  // seperti GitHub/GitLab

    // Create repository + remote, lalu deteksi repo/branch tanpa proses.
    CHECK(RunGitSteps(git::PlanInit(a, "main", remote)));
    Make("git/a/sub/d.txt", "d\n");
    CHECK(git::FindRoot(a + "/sub") == Norm(a));
    CHECK(git::ReadHead(a).branch == "main");
    CHECK(GitOut(a, {"remote", "get-url", "origin"}) == remote.utf8_string());
    CHECK(git::Query(a, {"config", "user.name"}) != 0);  // identitas belum diatur → dialog Commit menanyakannya

    // Commit sebagian file (spasi, unicode, karakter glob), pesan dengan kutip & baris baru.
    Make("git/a/a.txt", "satu\n");
    Make("git/a/b c.txt", "b\n");
    Make("git/a/x[1].txt", "x\n");
    Make("git/a/x1.txt", "jangan ikut\n");
    Make("git/a/\xC3\xBC.txt", "u\n");
    std::string st;
    git::Query(a, {"status", "--porcelain=v1", "-z"}, &st);
    CHECK(git::ParseStatusZ(st).size() == 6);  // 5 file + folder sub/
    CHECK(RunGitSteps(git::PlanCommit(a, {"a.txt", "b c.txt", "x[1].txt"}, "Pertama: \"kutip\"\nbaris dua")));
    CHECK(GitOut(a, {"ls-files"}) == "a.txt\nb c.txt\nx[1].txt");  // x1.txt tidak ikut walau cocok pola x[1]
    CHECK(GitOut(a, {"log", "-1", "--format=%B"}) == "Pertama: \"kutip\"\nbaris dua");
    st.clear();
    git::Query(a, {"status", "--porcelain=v1", "-z"}, &st);
    CHECK(git::ParseStatusZ(st).size() == 3);  // x1.txt, ü.txt, sub/
    CHECK(RunGitSteps(git::PlanCommit(a, {}, "Kedua")));
    st.clear();
    git::Query(a, {"status", "--porcelain=v1", "-z"}, &st);
    CHECK(st.empty());

    // Push pertama (set upstream), clone, push dari klon, pull.
    CHECK(RunGitSteps(git::PlanPush(a, "origin", "main", true)));
    CHECK(GitOut(a, {"rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{u}"}) == "origin/main");
    CHECK(RunGitSteps(git::PlanClone(remote, b)));
    CHECK(git::ReadHead(b).branch == "main" && wxFileName::FileExists(b + "/\xC3\xBC.txt"));
    Make("git/b/a.txt", "satu\ndari b\n");
    CHECK(RunGitSteps(git::PlanCommit(b, {}, "Dari b")));
    CHECK(RunGitSteps(git::PlanPush(b, "", "", false)));
    CHECK(RunGitSteps(git::PlanPull(a, true)));
    LoadedFile lf;
    wxString err;
    CHECK(ReadTextFile(a + "/a.txt", &lf, &err) && lf.utf8 == "satu\ndari b\n");

    // Branch: buat & pindah, kembali, dan branch remote yang belum ada lokalnya.
    CHECK(RunGitSteps(git::PlanSwitch(a, "fitur-baru", git::SwitchKind::Create)) && git::ReadHead(a).branch == "fitur-baru");
    CHECK(RunGitSteps(git::PlanSwitch(a, "main", git::SwitchKind::Local)) && git::ReadHead(a).branch == "main");
    CHECK(RunGitSteps(git::PlanSwitch(b, "dari-b", git::SwitchKind::Create)));
    CHECK(RunGitSteps(git::PlanPush(b, "origin", "dari-b", true)));
    CHECK(RunGitSteps(git::PlanSwitch(b, "main", git::SwitchKind::Local)));
    CHECK(RunGitSteps(git::PlanPull(a, true)));
    std::string refs;
    git::Query(a, {"for-each-ref", "--format=%(refname)%09%(HEAD)%09%(upstream:short)", "refs/heads", "refs/remotes"},
               &refs);
    const std::vector<git::Branch> ro = git::RemoteOnly(git::ParseRefs(refs));
    CHECK(ro.size() == 1 && !ro.empty() && ro[0].name == "origin/dari-b");
    CHECK(RunGitSteps(git::PlanSwitch(a, "origin/dari-b", git::SwitchKind::TrackRemote)) &&
          git::ReadHead(a).branch == "dari-b");
    CHECK(RunGitSteps(git::PlanSwitch(a, "main", git::SwitchKind::Local)));

    // Conflict saat pull: file yang bentrok terdeteksi lewat git (tanpa membaca teks pesan).
    Make("git/b/a.txt", "versi b\n");
    CHECK(RunGitSteps(git::PlanCommit(b, {}, "b ubah")) && RunGitSteps(git::PlanPush(b, "", "", false)));
    Make("git/a/a.txt", "versi a\n");
    CHECK(RunGitSteps(git::PlanCommit(a, {}, "a ubah")));
    CHECK(!RunGitSteps(git::PlanPull(a, true), false));  // gagal karena conflict, memang diharapkan
    std::string conflicted;
    git::Query(a, {"diff", "--name-only", "--diff-filter=U", "-z"}, &conflicted);
    const std::vector<wxString> cf = git::SplitNul(conflicted);
    CHECK(cf.size() == 1 && !cf.empty() && cf[0] == "a.txt");
    CHECK(git::FirstConflictLine(a + "/a.txt") == 1);

    // History dari git sungguhan (format yang sama dengan jendela History).
    std::string hist;
    git::Query(a, {"log", "--graph", "--all", "-n", "50", "--format=%x1f%h%x1f%D%x1f%s%x1f%an%x1f%ar"}, &hist);
    bool sawKedua = false, sawMain = false;
    for (const git::LogLine& l : git::ParseGraphLog(hist)) {
        sawKedua |= l.subject == "Kedua";
        sawMain |= l.refs.Contains("main");
    }
    CHECK(sawKedua && sawMain);
    std::string refl;
    git::Query(a, {"reflog", "-n", "30", "--date=relative", "--format=%h%x1f%gs%x1f%gd"}, &refl);
    bool sawSwitch = false;
    for (const git::RefLogLine& l : git::ParseReflog(refl)) sawSwitch |= l.action.StartsWith("checkout: moving from");
    CHECK(sawSwitch);

    for (const char* v : vars) wxUnsetEnv(v);
}

// --- terminal ---------------------------------------------------------------

static void Feed(VtScreen& vt, const std::string& s) { vt.Write(s.data(), s.size()); }

// Seluruh riwayat dan layar, tanpa baris kosong di ujungnya.
static std::string All(const VtScreen& vt) {
    std::string s = TermText(vt, {{vt.FirstLine(), 0}, {vt.ScreenLine() + vt.Rows() - 1, vt.Cols()}});
    s.erase(s.find_last_not_of('\n') + 1);
    return s;
}

static std::string After(const std::string& input, int cols = 10, int rows = 4) {
    VtScreen vt(cols, rows);
    Feed(vt, input);
    return All(vt);
}

static VtScreen::Style StyleAt(const std::string& input, int col) {
    VtScreen vt(20, 2);
    Feed(vt, input);
    VtScreen::Row scratch;
    return vt.Line(0, &scratch).cells[static_cast<size_t>(col)].style;
}

static void TestTerminalText() {
    CHECK(After("satu\r\ndua\btiga") == "satu\ndutiga");
    CHECK(After("a\tb") == "a       b");
    CHECK(After("\x1b[31mmer\x1b[0mah") == "merah");
    {  // karakter UTF-8 dan urutan escape terpotong di antara dua pembacaan
        VtScreen vt(10, 2);
        for (char c : std::string("é漢\x1b[1;32m😀ok")) Feed(vt, std::string(1, c));
        CHECK(All(vt) == "é漢😀ok");
        CHECK(vt.CursorX() == 1 + 2 + 2 + 2);
    }
    CHECK(After("a\xFFz") == "a\xEF\xBF\xBDz");           // byte rusak → U+FFFD
    CHECK(After("e\xCC\x81x") == "e\xCC\x81x");            // aksen gabungan menempati satu sel
    {
        VtScreen vt(10, 2);
        Feed(vt, "👨‍👩‍👧x");  // emoji gabungan: satu karakter dua kolom
        CHECK(vt.CursorX() == 3 && All(vt) == "👨‍👩‍👧x");
    }
    // Baris yang terbungkus disalin utuh; enter sungguhan tetap memisahkan.
    CHECK(After("abcdefghijklm\r\nn") == "abcdefghijklm\nn");
    CHECK(After("abcdefghi漢z") == "abcdefghi漢z");           // karakter lebar tidak dibelah di ujung baris
    CHECK(After("\x1b[?7labcdefghijXYZ") == "abcdefghiZ");   // autowrap mati

    CHECK(After("abc\x1b[1;2HX") == "aXc");
    CHECK(After("abcdef\x1b[3D\x1b[K") == "abc");
    CHECK(After("abc\r\ndef\x1b[1;1H\x1b[J") == "");
    CHECK(After("abcdef\r\x1b[2C\x1b[2P") == "abef");
    CHECK(After("abcdef\r\x1b[2C\x1b[2@") == "ab  cdef");
    CHECK(After("a\r\nb\r\nc\x1b[2;1H\x1b[L") == "a\n\nb\nc");
    CHECK(After("a\r\nb\r\nc\x1b[2;1H\x1b[M") == "a\nc");
    CHECK(After("-\x1b[5b") == "------");
    CHECK(After("1\r\n2\r\n3\r\n4\x1b[2;3r\x1b[3;1H\nX") == "1\n3\nX\n4");  // daerah gulir
    CHECK(After("\x1b(0lqk\x1b(B-") == "┌─┐-");                               // garis kotak DEC
}

static void TestTerminalState() {
    using V = VtScreen;
    CHECK(StyleAt("\x1b[1;4;31mx", 0) == (V::Style{V::kPalette | 1, 0, V::kBold | V::kUnderline, 0}));
    CHECK(StyleAt("\x1b[95;44mx", 0) == (V::Style{V::kPalette | 13, V::kPalette | 4, 0, 0}));
    CHECK(StyleAt("\x1b[38;5;200mx", 0).fg == (V::kPalette | 200));
    CHECK(StyleAt("\x1b[38;2;1;2;3mx", 0).fg == (V::kRgb | 0x010203));
    CHECK(StyleAt("\x1b[38:2::1:2:3mx", 0).fg == (V::kRgb | 0x010203));
    CHECK(StyleAt("\x1b[38:5:9mx", 0).fg == (V::kPalette | 9));
    CHECK(StyleAt("\x1b[4:3mx", 0).flags == V::kUnderline);
    CHECK(StyleAt("\x1b[1;2;3;7;9mx\x1b[22;23;27;29my", 1).flags == 0);
    CHECK(StyleAt("\x1b[41m\x1b[K", 5).bg == (V::kPalette | 1));  // hapus memakai warna latar aktif

    {  // layar alternatif: isi utama dan kursornya kembali, tanpa bekas di riwayat
        V vt(10, 3);
        Feed(vt, "utama\x1b[?1049h\x1b[Hpenuh");
        CHECK(vt.AltScreen() && All(vt) == "penuh");
        Feed(vt, "\x1b[?1049l!");
        CHECK(!vt.AltScreen() && All(vt) == "utama!");
    }
    {  // riwayat
        V vt(10, 3);
        for (int i = 0; i < 6000; ++i) Feed(vt, std::to_string(i) + "\r\n");
        CHECK(vt.HistorySize() == 5000 && vt.FirstLine() == 6000 - 5000 - 2);
        V::Row scratch;
        CHECK(vt.Line(vt.FirstLine(), &scratch).Text(0) == U"9" && All(vt).substr(0, 8) == "998\n999\n");
        Feed(vt, "\x1b[3J");
        CHECK(vt.HistorySize() == 0 && All(vt) == "5998\n5999");
        CHECK(vt.Line(vt.FirstLine() - 7, &scratch).Text(0) == U"5");  // baris yang baru saja dihapus
        Feed(vt, "x\r\ny\r\nz\r\n\x1b" "c");
        CHECK(vt.HistorySize() == 0 && vt.Line(vt.FirstLine() - 1, &scratch).Text(0).empty());
    }
    {  // ukuran jendela: isi yang tertutup kembali saat dilebarkan
        V vt(10, 3);
        Feed(vt, "abcdefgh\r\nx");
        vt.Resize(4, 3);
        CHECK(vt.Cols() == 4 && vt.CursorX() < 4);
        vt.Resize(10, 5);
        CHECK(vt.Rows() == 5 && All(vt) == "abcdefgh\nx");
        for (int n = 1; n < 60; ++n) {
            vt.Resize(1 + n * 7 % 23, 1 + n * 5 % 11);
            Feed(vt, "漢字ab\x1b[?1049h😀\x1b[2;2H\x1b[?1049l\r\n");
        }
        CHECK(vt.CursorX() < vt.Cols() && vt.CursorY() < vt.Rows());
    }

    V vt(80, 24);
    std::string reply, title, copied;
    int bells = 0;
    vt.onReply = [&](const std::string& s) { reply += s; };
    vt.onTitle = [&](const std::string& s) { title = s; };
    vt.onClipboard = [&](const std::string& s) { copied = s; };
    vt.onBell = [&] { ++bells; };
    vt.program = "turboIDE(9)";
    const auto ask = [&](const std::string& s) {
        reply.clear();
        Feed(vt, s);
        return reply;
    };
    Feed(vt, "\x1b[?1;1002;1004;1006;2004;2026;2031h\x1b[?25l\x1b[6 q");
    CHECK(vt.AppCursorKeys() && vt.MouseMode() == V::Mouse::Drag && vt.MouseSgr() && vt.FocusEvents());
    CHECK(vt.BracketedPaste() && vt.Synchronizing() && vt.SchemeEvents() && !vt.CursorVisible());
    CHECK(vt.Shape() == V::CursorShape::Bar);
    Feed(vt, "\x1b[?1;1002;1004;1006;2004;2026;2031l\x1b[?25h\x1b[0 q");
    CHECK(!vt.AppCursorKeys() && vt.MouseMode() == V::Mouse::Off && !vt.BracketedPaste() && !vt.Synchronizing());
    CHECK(vt.CursorVisible() && vt.Shape() == V::CursorShape::Block);

    CHECK(ask("\x1b[3;5H\x1b[6n") == "\x1b[3;5R");
    CHECK(ask("\x1b[5n") == "\x1b[0n");
    CHECK(ask("\x1b[c").compare(0, 3, "\x1b[?") == 0 && reply.back() == 'c');
    CHECK(ask("\x1b[>q") == "\x1bP>|turboIDE(9)\x1b\\");
    CHECK(ask("\x1b[?2026$p") == "\x1b[?2026;2$y" && ask("\x1b[?9999$p") == "\x1b[?9999;0$y");
    vt.palette.bg = 0x1E2030;
    CHECK(ask("\x1b]11;?\x07").find("\x1b]11;rgb:1e1e/2020/3030") == 0);

    Feed(vt, "\x1b]0;judul é\x07\x07");
    CHECK(title == "judul é" && bells == 1);
    Feed(vt, "\x1b]52;c;aGFsbw==\x07");
    CHECK(copied == "halo");
    CHECK(ask("\x1b]52;c;?\x07").empty());  // isi clipboard tidak pernah diberikan ke program
    Feed(vt, "\x1bP1$qm\x1b\\\x1b_abaikan\x1b\\\x1b[2J\x1b[Hok");
    CHECK(All(vt) == "ok");
}

static void TestTerminalInput() {
    using namespace terminput;
    CHECK(Encode(Key::Up, {}, false) == "\x1b[A" && Encode(Key::Up, {}, true) == "\x1bOA");
    CHECK(Encode(Key::Left, {false, false, true}, true) == "\x1b[1;5D" && Encode(Key::End, {}, false) == "\x1b[F");
    CHECK(Encode(Key::PageUp, {}, false) == "\x1b[5~" && Encode(Key::Delete, {true, false, false}, false) == "\x1b[3;2~");
    CHECK(Encode(Key::F1, {}, false) == "\x1bOP" && Encode(Key::F5, {}, false) == "\x1b[15~" &&
          Encode(Key::F12, {}, false) == "\x1b[24~");
    CHECK(Encode(Key::Enter, {}, false) == "\r" && Encode(Key::Enter, {true, false, false}, false) == "\x1b\r");
    CHECK(Encode(Key::Tab, {true, false, false}, false) == "\x1b[Z" && Encode(Key::Backspace, {}, false) == "\x7f");
    CHECK(Encode(Key::Backspace, {false, true, false}, false) == "\x1b\x7f");
    CHECK(Ctrl('c', false, false) == "\x03" && Ctrl('C', false, true) == "\x1b\x03" && Ctrl('[', false, false) == "\x1b");
    CHECK(Ctrl(' ', false, false) == std::string(1, '\0') && Ctrl('1', false, false).empty());

    CHECK(terminput::Mouse(0, true, 4, 9, {}, true) == "\x1b[<0;5;10M");
    CHECK(terminput::Mouse(0, false, 4, 9, {}, true) == "\x1b[<0;5;10m");
    CHECK(terminput::Mouse(64, true, 0, 0, {false, false, true}, true) == "\x1b[<80;1;1M");
    CHECK(terminput::Mouse(0, true, 0, 0, {}, false) == "\x1b[M !!" && terminput::Mouse(0, true, 300, 0, {}, false).empty());

    CHECK(Paste("a\r\nb\nc", false) == "a\rb\rc");
    CHECK(Paste("a\x1b[201~rm\n", true) == "\x1b[200~a[201~rm\r\x1b[201~");  // tidak bisa keluar dari mode tempel
}

static void TestTerminalSelection() {
    VtScreen vt(20, 6);
    Feed(vt, "buka /tmp/a-b.txt:12\r\nlihat (https://contoh.id/hal?x=1), ya\r\n漢字 teks\r\n");
    Feed(vt, "\x1b]8;;file:///tmp/a.txt#L3\x07tautan\x1b]8;;\x07 biasa");
    const auto word = [&](long long line, int col) { return TermText(vt, TermWordAt(vt, {line, col})); };
    CHECK(word(0, 7) == "/tmp/a-b.txt:12" && word(0, 0) == "buka");
    CHECK(word(3, 0) == "漢字" && word(3, 1) == "漢字");  // klik di paruh kanan karakter lebar
    CHECK(TermText(vt, TermLineAt(vt, {2, 1})) == "lihat (https://contoh.id/hal?x=1), ya");
    CHECK(TermLinkAt(vt, {1, 10}) == "https://contoh.id/hal?x=1" && TermLinkAt(vt, {2, 2}) == "https://contoh.id/hal?x=1");
    CHECK(TermLinkAt(vt, {1, 0}).empty() && TermLinkAt(vt, {99, 0}).empty());
    CHECK(TermLinkAt(vt, {4, 2}) == "file:///tmp/a.txt#L3" && TermLinkAt(vt, {4, 8}).empty());
    {
        VtScreen narrow(5, 3);
        Feed(narrow, "漢字漢字");  // kolom kelima tidak cukup untuk karakter ketiga
        CHECK(TermText(narrow, TermWordAt(narrow, {0, 0})) == "漢字漢字" && TermText(narrow, TermWordAt(narrow, {0, 4})) == "漢字漢字");
    }
    CHECK(TermText(vt, {{0, 5}, {0, 9}}) == "/tmp" && TermText(vt, {{3, 0}, {4, 6}}) == "漢字 teks\ntautan");
}

static void TestAgentReference() {
    const wxString dir = Norm("/proj"), in = Norm("/proj/src/a.txt"), space = Norm("/proj/dir dua/b c.txt"), out = Norm("/lain/x.txt");
    wxString outside = out;
#ifdef __WXMSW__
    outside.Replace("\\", "/");
#endif
    CHECK(AgentReference(AiProvider::Claude, in, dir, 0, 0) == "@src/a.txt");
    CHECK(AgentReference(AiProvider::Claude, in, dir, 2, 3) == "@src/a.txt#L2-3");
    CHECK(AgentReference(AiProvider::Claude, in, dir, 2, 2) == "@src/a.txt#L2");
    CHECK(AgentReference(AiProvider::Claude, space, dir, 2, 3) == "@\"dir dua/b c.txt#L2-3\"");
    CHECK(AgentReference(AiProvider::Claude, out, dir, 0, 0) == "@" + outside);
    CHECK(AgentReference(AiProvider::Gemini, space, dir, 2, 3) == "@dir\\ dua/b\\ c.txt (baris 2-3)");
    CHECK(AgentReference(AiProvider::OpenAI, in, dir, 2, 3) == "src/a.txt:2-3");
}

int main(int argc, char** argv) {
    EnsureUtf8Locale();  // sama seperti aplikasi: literal UTF-8 → wxString
    wxInitializer init(argc, argv);
    if (!init.IsOk()) return 2;
    g_tmp = wxFileName::CreateTempFileName("turbotest");
    wxRemoveFile(g_tmp);
    wxFileName::Mkdir(g_tmp, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxSetEnv("TURBOIDE_CONFIG_DIR", g_tmp + "/config");
    g_fakeTool = wxStandardPaths::Get().GetExecutablePath();
    config::Init();
    TestUtf8Literals();
    TestErrorParser();
    TestErrorParserRobust();
    TestShellErrors();
    TestLanguages();
    TestTextLanguages();
    TestMarkdown();
    TestLog();
    TestIndentDetect();
    TestJavaPlans();
    TestOtherPlans();
    TestJsonAndSse();
    TestFileIO();
    TestStdinFeeder();
    TestAuthStatus();
    TestTerminalText();
    TestTerminalState();
    TestTerminalInput();
    TestTerminalSelection();
    TestAgentReference();
    TestGitParsers();
    TestGitIntegration();
    TestSqlSslTunnel();
    wxFileName::Rmdir(g_tmp, wxPATH_RMDIR_RECURSIVE);
    std::printf("%d lulus, %d gagal\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
