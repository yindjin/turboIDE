// Uji logika non-GUI: parser error, deteksi bahasa/indent, rencana build,
// validasi JSON, parser SSE. Jalankan: ctest atau ./turbo_tests
#include "ai/AuthStatus.h"
#include "ai/SseParser.h"
#include "build/BuildPlan.h"
#include "build/ErrorParser.h"
#include "build/Toolchains.h"
#include "editor/Document.h"
#include "editor/FileIO.h"
#include "editor/Indent.h"
#include "lang/Languages.h"
#include "util/Config.h"
#include "util/Json.h"
#include "util/StdinFeeder.h"
#include "util/Utf8Locale.h"

#include <wx/app.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/process.h>
#include <wx/stdpaths.h>
#include <wx/stc/stc.h>
#include <wx/utils.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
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

static void TestIndentDetect() {
    bool tabs = false;
    int w = 0;
    std::string four = "class A {\n    void f() {\n        x();\n    }\n}\n";
    CHECK(indent::Detect(four.data(), four.size(), &tabs, &w) && !tabs && w == 4);
    std::string two = "a:\n  b:\n    c: 1\n  d: 2\n";
    CHECK(indent::Detect(two.data(), two.size(), &tabs, &w) && !tabs && w == 2);
    std::string tab = "def f():\n\tif x:\n\t\treturn 1\n";
    CHECK(indent::Detect(tab.data(), tab.size(), &tabs, &w) && tabs);
    std::string flat = "a\nb\nc\n";
    CHECK(!indent::Detect(flat.data(), flat.size(), &tabs, &w));
    CHECK(DetectEol("a\r\nb\r\n", 6) == wxSTC_EOL_CRLF);
    CHECK(DetectEol("a\nb\n", 4) == wxSTC_EOL_LF);
}

static BuildPlan Plan(BuildAction a, const wxString& path, LangId lang, const ProjectSettings& ps,
                      const std::string& text = {}) {
    static Document doc;
    doc = Document();
    doc.path = path;
    doc.lang = lang;
    BuildRequest r;
    r.action = a;
    r.doc = &doc;
    r.ps = &ps;
    r.text = text;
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
    TestLanguages();
    TestIndentDetect();
    TestJavaPlans();
    TestOtherPlans();
    TestJsonAndSse();
    TestFileIO();
    TestStdinFeeder();
    TestAuthStatus();
    wxFileName::Rmdir(g_tmp, wxPATH_RMDIR_RECURSIVE);
    std::printf("%d lulus, %d gagal\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
