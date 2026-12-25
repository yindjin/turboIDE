#include "build/BuildPlan.h"

#include "build/Toolchains.h"
#include "editor/Document.h"
#include "util/Config.h"
#include "util/Paths.h"
#include "util/Secrets.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/utils.h>

#include <cstdint>
#include <regex>
#include <set>

// --- ProjectSettings ----------------------------------------------------------

namespace {

uint64_t Fnv1a(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

wxString Hex(uint64_t v) { return wxString::Format("%016llx", static_cast<unsigned long long>(v)); }
wxString Sep() { return wxString(wxFileName::GetPathSeparator()); }
wxString Join(const wxString& a, const wxString& b) { return a + Sep() + b; }

}  // namespace

const char* JavaToolName(JavaTool t) {
    switch (t) {
        case JavaTool::Auto: return "Auto";
        case JavaTool::Javac: return "javac";
        case JavaTool::Ant: return "Ant";
        case JavaTool::Gradle: return "Gradle";
        case JavaTool::Maven: return "Maven";
    }
    return "Auto";
}

wxString ProjectSettings::Group() const {
    return dir.empty() ? wxString("project_global") : "project_" + Hex(Fnv1a(dir.utf8_string()));
}

wxString ProjectSettings::SecretService(LangId dialect) const {
    return wxString("turboIDE.sql.") + (dialect == LangId::PostgreSQL ? "pg." : "mysql.") + Group();
}

ProjectSettings ProjectSettings::Load(const wxString& dir) {
    ProjectSettings p;
    p.dir = dir;
    const wxString g = p.Group() + "/";
    long jt = config::Int(g + "java_tool", 0);
    p.javaTool = static_cast<JavaTool>(jt >= 0 && jt <= 4 ? jt : 0);
    p.sqlDefault = config::Str(g + "sql_default", "mysql") == "pgsql" ? LangId::PostgreSQL : LangId::MySQL;
    auto conn = [&g](const wxString& pre, const wxString& defPort) {
        SqlConn c;
        c.host = config::Str(g + pre + "_host", "127.0.0.1");
        c.port = config::Str(g + pre + "_port", defPort);
        c.user = config::Str(g + pre + "_user");
        c.database = config::Str(g + pre + "_db");
        const long ssl = config::Int(g + pre + "_ssl", 0);
        c.ssl = static_cast<SslMode>(ssl >= 0 && ssl <= 3 ? ssl : 0);
        c.sslCa = config::Str(g + pre + "_ssl_ca");
        c.sslCert = config::Str(g + pre + "_ssl_cert");
        c.sslKey = config::Str(g + pre + "_ssl_key");
        c.ssh = config::Bool(g + pre + "_ssh", false);
        c.sshHost = config::Str(g + pre + "_ssh_host");
        c.sshPort = config::Str(g + pre + "_ssh_port", "22");
        c.sshUser = config::Str(g + pre + "_ssh_user");
        c.sshKey = config::Str(g + pre + "_ssh_key");
        return c;
    };
    p.mysql = conn("mysql", "3306");
    p.pg = conn("pg", "5432");
    p.phpPort = static_cast<int>(config::Int(g + "php_port", 8000));
    p.flutterDevice = config::Str(g + "flutter_device");
    return p;
}

void ProjectSettings::Save() const {
    const wxString g = Group() + "/";
    config::SetInt(g + "java_tool", static_cast<long>(javaTool));
    config::Set(g + "sql_default", sqlDefault == LangId::PostgreSQL ? "pgsql" : "mysql");
    auto conn = [&g](const wxString& pre, const SqlConn& c) {
        config::Set(g + pre + "_host", c.host);
        config::Set(g + pre + "_port", c.port);
        config::Set(g + pre + "_user", c.user);
        config::Set(g + pre + "_db", c.database);
        config::SetInt(g + pre + "_ssl", static_cast<long>(c.ssl));
        config::Set(g + pre + "_ssl_ca", c.sslCa);
        config::Set(g + pre + "_ssl_cert", c.sslCert);
        config::Set(g + pre + "_ssl_key", c.sslKey);
        config::SetBool(g + pre + "_ssh", c.ssh);
        config::Set(g + pre + "_ssh_host", c.sshHost);
        config::Set(g + pre + "_ssh_port", c.sshPort);
        config::Set(g + pre + "_ssh_user", c.sshUser);
        config::Set(g + pre + "_ssh_key", c.sshKey);
    };
    conn("mysql", mysql);
    conn("pg", pg);
    config::SetInt(g + "php_port", phpPort);
    config::Set(g + "flutter_device", flutterDevice);
    config::Flush();
}

// --- BuildPlan ----------------------------------------------------------------

namespace {

struct Ctx {
    const BuildRequest& r;
    BuildPlan& plan;
    wxString file, dir, name;  // path lengkap, folder, nama tanpa ekstensi
};

bool Need(BuildPlan& plan, const wxString& key, wxString* path) {
    *path = toolchains::Find(key);
    if (!path->empty()) return true;
    plan.error = wxString::Format("'%s' tidak ditemukan di PATH.\nInstall: %s — atau atur path-nya di Settings › Tools.",
                                  key, toolchains::InstallHint(key));
    return false;
}

BuildStep Step(const wxString& title, const wxArrayString& argv, const wxString& cwd) {
    BuildStep s;
    s.title = title;
    s.argv = argv;
    s.cwd = cwd;
    s.errCtx.cwd = cwd;
    return s;
}

wxArrayString Args(std::initializer_list<wxString> list) {
    wxArrayString a;
    for (const wxString& s : list) a.Add(s);
    return a;
}

bool IsInside(const wxString& file, const wxString& dir) {
    if (dir.empty()) return false;
    wxString d = dir;
    if (!d.EndsWith(Sep())) d += Sep();
    return file.StartsWith(d);
}

// Naik dari startDir mencari salah satu file penanda (pom.xml, Cargo.toml, …).
wxString FindUp(const wxString& startDir, std::initializer_list<const char*> names, wxString* which = nullptr) {
    wxFileName dir = wxFileName::DirName(startDir);
    const wxString home = wxGetHomeDir();
    for (int i = 0; i < 16; ++i) {
        wxString d = dir.GetPath();
        for (const char* n : names)
            if (wxFileName::FileExists(Join(d, n))) {
                if (which) *which = n;
                return d;
            }
        if (d == home || dir.GetDirCount() == 0) break;
        dir.RemoveLastDir();
    }
    return {};
}

std::string TrimStr(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

wxString CwdFor(const Ctx& c) { return IsInside(c.file, c.r.projectDir) ? c.r.projectDir : c.dir; }

// --- Java ---------------------------------------------------------------------

struct JavaInfo {
    wxString pkg, mainClass, srcRoot;
};

JavaInfo ParseJava(const Ctx& c) {
    JavaInfo j;
    const std::string& t = c.r.text;
    size_t pos = 0;
    for (int n = 0; pos < t.size() && n < 400; ++n) {
        size_t e = t.find('\n', pos);
        std::string line = TrimStr(t.substr(pos, e == std::string::npos ? std::string::npos : e - pos));
        if (line.rfind("package ", 0) == 0) {
            size_t semi = line.find(';');
            j.pkg = wxString::FromUTF8(TrimStr(line.substr(8, semi == std::string::npos ? std::string::npos : semi - 8)));
            break;
        }
        if (line.rfind("import ", 0) == 0 || line.find("class ") != std::string::npos) break;
        pos = e == std::string::npos ? t.size() : e + 1;
    }
    j.mainClass = j.pkg.empty() ? c.name : j.pkg + "." + c.name;
    j.srcRoot = c.dir;
    if (!j.pkg.empty()) {
        wxString rel = j.pkg;
        rel.Replace(".", Sep());
        if (c.dir.EndsWith(Sep() + rel)) j.srcRoot = c.dir.Left(c.dir.length() - rel.length() - 1);
    }
    return j;
}

wxArrayString Wrapper(const wxString& root, const char* unixName, const char* winName) {
    wxArrayString a;
#ifdef __WXMSW__
    wxString w = Join(root, winName);
    if (wxFileName::FileExists(w)) a.Add(w);
#else
    wxString w = Join(root, unixName);
    if (wxFileName::FileExists(w)) {
        if (!wxFileName::IsFileExecutable(w)) a.Add("/bin/sh");
        a.Add(w);
    }
#endif
    return a;
}

void JavaGradle(Ctx& c, const wxString& root) {
    wxArrayString base = Wrapper(root, "gradlew", "gradlew.bat");
    if (base.empty()) {
        wxString exe;
        if (!Need(c.plan, "gradle", &exe)) return;
        base.Add(exe);
    }
    auto with = [&](std::initializer_list<wxString> extra) {
        wxArrayString a = base;
        for (const wxString& s : extra) a.Add(s);
        return a;
    };
    c.plan.label = "Java · Gradle";
    if (c.r.action == BuildAction::Compile) {
        c.plan.steps.push_back(Step("Gradle classes", with({"--console=plain", "classes"}), root));
    } else {
        BuildStep s = Step("Gradle run", with({"--console=plain", "-q", "run"}), root);
        s.failHint = "Task 'run' butuh plugin 'application' + mainClass di build.gradle. "
                     "stdin hanya diteruskan bila diatur: run { standardInput = System.in }.";
        c.plan.steps.push_back(s);
    }
}

void JavaMaven(Ctx& c, const wxString& root, const JavaInfo& j) {
    wxArrayString base = Wrapper(root, "mvnw", "mvnw.cmd");
    if (base.empty()) {
        wxString exe;
        if (!Need(c.plan, "mvn", &exe)) return;
        base.Add(exe);
    }
    auto with = [&](std::initializer_list<wxString> extra) {
        wxArrayString a = base;
        for (const wxString& s : extra) a.Add(s);
        return a;
    };
    c.plan.label = "Java · Maven";
    if (c.r.action == BuildAction::Compile) {
        c.plan.steps.push_back(Step("Maven compile", with({"-B", "-ntp", "compile"}), root));
    } else {
        BuildStep s = Step("Maven exec:java", with({"-B", "-q", "-ntp", "compile", "exec:java", "-Dexec.mainClass=" + j.mainClass}), root);
        s.failHint = "exec:java menjalankan class dari file aktif (" + j.mainClass +
                     ") memakai exec-maven-plugin (diunduh otomatis saat pertama).";
        c.plan.steps.push_back(s);
    }
}

void JavaAnt(Ctx& c, const wxString& root) {
    wxString exe;
    if (!Need(c.plan, "ant", &exe)) return;
    wxString xml;
    wxFile f(Join(root, "build.xml"));
    if (f.IsOpened()) f.ReadAll(&xml);
    std::string s = xml.utf8_string();
    std::set<std::string> targets;
    static const std::regex re(R"re(<target\b[^>]*\bname\s*=\s*"([^"]+)")re");
    for (std::sregex_iterator it(s.begin(), s.end(), re), end; it != end; ++it) targets.insert((*it)[1]);
    wxString compileTarget = targets.count("compile") ? "compile" : targets.count("build") ? "build" : "";
    c.plan.label = "Java · Ant";
    wxArrayString a = Args({exe, "-emacs"});
    if (c.r.action == BuildAction::Compile) {
        if (!compileTarget.empty()) a.Add(compileTarget);
        c.plan.steps.push_back(Step("Ant " + (compileTarget.empty() ? wxString("(default)") : compileTarget), a, root));
        return;
    }
    if (!targets.count("run")) {
        c.plan.error = "build.xml tidak punya target 'run'. Tambahkan <target name=\"run\"> atau pilih javac/Maven/Gradle "
                       "di menu Run › Java Build Tool.";
        return;
    }
    if (c.r.action == BuildAction::CompileRun && !compileTarget.empty()) a.Add(compileTarget);
    a.Add("run");
    c.plan.steps.push_back(Step("Ant run", a, root));
}

void JavaJavac(Ctx& c, const JavaInfo& j) {
    wxString javac, java;
    if (!Need(c.plan, "javac", &javac)) return;
    if (c.r.action != BuildAction::Compile && !Need(c.plan, "java", &java)) return;
    wxString out = Join(paths::CacheSubdir("java"), Hex(Fnv1a(j.srcRoot.utf8_string())));
    wxFileName::Mkdir(out, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    c.plan.label = "Java · javac";
    BuildStep compile = Step("javac", Args({javac, "-encoding", "UTF-8", "-d", out, "-sourcepath", j.srcRoot, c.file}), c.dir);
    if (c.r.action == BuildAction::Compile) {
        c.plan.steps.push_back(compile);
        return;
    }
    // Selalu compile sebelum Run: file lain (mis. Helper.java) bisa berubah tanpa
    // menyentuh file aktif; javac + -sourcepath ikut mengompilasi dependensinya.
    c.plan.steps.push_back(compile);
    wxArrayString run = Args({java});
#ifdef __WXMSW__
    run.Add("-Dstdout.encoding=UTF-8");
    run.Add("-Dstderr.encoding=UTF-8");
#endif
    run.Add("-cp");
    run.Add(out);
    run.Add(j.mainClass);
    c.plan.steps.push_back(Step("java " + j.mainClass, run, CwdFor(c)));
}

void PlanJava(Ctx& c) {
    JavaInfo j = ParseJava(c);
    JavaTool tool = c.r.ps ? c.r.ps->javaTool : JavaTool::Auto;
    wxString which;
    wxString root;
    if (tool == JavaTool::Auto) {
        root = FindUp(c.dir, {"build.gradle", "build.gradle.kts", "settings.gradle", "settings.gradle.kts", "pom.xml",
                               "build.xml"}, &which);
        if (root.empty()) tool = JavaTool::Javac;
        else if (which == "pom.xml") tool = JavaTool::Maven;
        else if (which == "build.xml") tool = JavaTool::Ant;
        else tool = JavaTool::Gradle;
    } else if (tool == JavaTool::Gradle) {
        root = FindUp(c.dir, {"build.gradle", "build.gradle.kts", "settings.gradle", "settings.gradle.kts"});
        if (root.empty()) c.plan.error = "build.gradle tidak ditemukan di folder file ini atau di atasnya.";
    } else if (tool == JavaTool::Maven) {
        root = FindUp(c.dir, {"pom.xml"});
        if (root.empty()) c.plan.error = "pom.xml tidak ditemukan di folder file ini atau di atasnya.";
    } else if (tool == JavaTool::Ant) {
        root = FindUp(c.dir, {"build.xml"});
        if (root.empty()) c.plan.error = "build.xml tidak ditemukan di folder file ini atau di atasnya.";
    }
    if (!c.plan.error.empty()) return;
    switch (tool) {
        case JavaTool::Gradle: JavaGradle(c, root); break;
        case JavaTool::Maven: JavaMaven(c, root, j); break;
        case JavaTool::Ant: JavaAnt(c, root); break;
        default: JavaJavac(c, j); break;
    }
}

// --- bahasa lain --------------------------------------------------------------

wxArrayString PythonArgs(const wxString& exe) {
    wxArrayString a = Args({exe});
    wxString base = wxFileName(exe).GetName().Lower();
    if (base == "py") a.Add("-3");
    return a;
}

void PlanPython(Ctx& c) {
    wxString py;
    if (!Need(c.plan, "python", &py)) return;
    c.plan.label = "Python";
    BuildStep check = Step("py_compile", PythonArgs(py), c.dir);
    check.argv.Add("-m");
    check.argv.Add("py_compile");
    check.argv.Add(c.file);
    check.env["PYTHONPYCACHEPREFIX"] = paths::CacheSubdir("pycache");
    BuildStep run = Step("python", PythonArgs(py), CwdFor(c));
    run.argv.Add("-u");
    run.argv.Add(c.file);
    if (c.r.action == BuildAction::Compile || c.r.action == BuildAction::CompileRun) c.plan.steps.push_back(check);
    if (c.r.action != BuildAction::Compile) c.plan.steps.push_back(run);
}

void PlanPhp(Ctx& c) {
    wxString php;
    if (!Need(c.plan, "php", &php)) return;
    c.plan.label = "PHP";
    if (c.r.action == BuildAction::Serve) {
        wxString root = IsInside(c.file, c.r.projectDir) ? c.r.projectDir : c.dir;
        int port = c.r.ps ? c.r.ps->phpPort : 8000;
        wxString rel = c.file.Mid(root.length() + 1);
        rel.Replace("\\", "/");
        rel.Replace(" ", "%20");
        BuildStep s = Step("PHP server", Args({php, "-S", wxString::Format("localhost:%d", port), "-t", root}), root);
        s.openUrlAfterStart = wxString::Format("http://localhost:%d/", port) + rel;
        c.plan.steps.push_back(s);
        return;
    }
    if (c.r.action == BuildAction::Compile || c.r.action == BuildAction::CompileRun)
        c.plan.steps.push_back(Step("php -l", Args({php, "-l", c.file}), c.dir));
    if (c.r.action != BuildAction::Compile) c.plan.steps.push_back(Step("php", Args({php, c.file}), CwdFor(c)));
}

void PlanNode(Ctx& c) {
    wxString node;
    if (!Need(c.plan, "node", &node)) return;
    c.plan.label = "JavaScript · Node";
    if (c.r.action == BuildAction::Compile || c.r.action == BuildAction::CompileRun)
        c.plan.steps.push_back(Step("node --check", Args({node, "--check", c.file}), c.dir));
    if (c.r.action != BuildAction::Compile) c.plan.steps.push_back(Step("node", Args({node, c.file}), CwdFor(c)));
}

void PlanShell(Ctx& c) {
    // Shell dari baris "#!" skripnya, seperti saat dijalankan dari terminal; tanpa itu dari ekstensinya.
    Shebang bang = ParseShebang(c.r.text.data(), c.r.text.size());
    if (!IsShellProgram(bang.program)) {
        const wxString file = c.file.AfterLast(wxFileName::GetPathSeparator()).Lower();
        bang = {};
        bang.program = file.EndsWith(".zsh") || file.StartsWith(".z") ? "zsh" : file.EndsWith(".ksh") ? "ksh" : "bash";
    }
    wxString shell, script = c.file;
#ifdef __WXMSW__
    if (bang.program != "zsh") bang.program = "bash";  // Git Bash juga menjalankan skrip sh/dash/ksh
    script.Replace("\\", "/");                         // supaya dirname "$0" di dalam skrip benar
#else
    // Tanpa ini pesannya menyesatkan ("unexpected end of file"). Git Bash di Windows menerima CRLF.
    const size_t firstEol = c.r.text.find('\n');
    if (firstEol != std::string::npos && firstEol > 0 && c.r.text[firstEol - 1] == '\r') {
        c.plan.error = "Skrip ini memakai akhir baris CRLF (Windows), yang ditolak shell. "
                       "Klik CRLF di status bar, pilih LF, lalu jalankan lagi.";
        return;
    }
    if (bang.program != "bash" || toolchains::Override("bash").empty()) shell = wxString::FromUTF8(bang.path);
    if (!wxFileName::IsFileExecutable(shell)) shell.clear();
#endif
    if (shell.empty() && bang.program == "bash" && !Need(c.plan, "bash", &shell)) return;
    if (shell.empty()) shell = toolchains::Find(bang.program);
    if (shell.empty()) {
        c.plan.error = wxString::FromUTF8(bang.program) + " tidak ditemukan di PATH (diminta oleh skrip ini).";
        return;
    }
    c.plan.label = wxString("Shell · ") + wxString::FromUTF8(bang.program);
    BuildStep check = Step(bang.program + " -n", Args({shell, "-n", script}), c.dir);
    BuildStep run = Step(bang.program, Args({shell}), CwdFor(c));
    for (const std::string& a : bang.args) run.argv.Add(wxString::FromUTF8(a));
    run.argv.Add(script);
    // Dengan TERM=dumb milik Runner, `clear` dan `tput setaf 1` gagal, dan skrip ber-`set -e` ikut
    // berhenti. Kode warnanya sendiri dibuang Runner.
    run.env["TERM"] = "xterm-256color";
    check.errCtx.script = run.errCtx.script = script.utf8_string();
    if (c.r.action == BuildAction::Compile || c.r.action == BuildAction::CompileRun) c.plan.steps.push_back(check);
    if (c.r.action != BuildAction::Compile) c.plan.steps.push_back(run);
}

void PlanRust(Ctx& c) {
    wxString root = FindUp(c.dir, {"Cargo.toml"});
    if (!root.empty()) {
        wxString cargo;
        if (!Need(c.plan, "cargo", &cargo)) return;
        c.plan.label = "Rust · Cargo";
        if (c.r.action == BuildAction::Compile)
            c.plan.steps.push_back(Step("cargo build", Args({cargo, "build", "--color", "never"}), root));
        else
            c.plan.steps.push_back(Step("cargo run", Args({cargo, "run", "--color", "never"}), root));
        return;
    }
    wxString rustc;
    if (!Need(c.plan, "rustc", &rustc)) return;
    c.plan.label = "Rust · rustc";
    wxString out = Join(paths::CacheSubdir("rust"), c.name + "-" + Hex(Fnv1a(c.file.utf8_string())).Left(8));
#ifdef __WXMSW__
    out += ".exe";
#endif
    BuildStep compile = Step("rustc", Args({rustc, "--edition", "2024", "--color", "never", "-o", out, c.file}), c.dir);
    if (c.r.action == BuildAction::Compile) {
        c.plan.steps.push_back(compile);
        return;
    }
    c.plan.steps.push_back(compile);  // `mod x;` bisa menarik file lain → jangan percaya timestamp file aktif
    c.plan.steps.push_back(Step(c.name, Args({out}), CwdFor(c)));
}

const char* DefaultFlutterDevice() {
#if defined(__WXOSX__)
    return "macos";
#elif defined(__WXMSW__)
    return "windows";
#else
    return "linux";
#endif
}

// Flutter bila pubspec.yaml memakai SDK flutter; selain itu Dart biasa.
void PlanDart(Ctx& c) {
    const wxString root = FindUp(c.dir, {"pubspec.yaml"});
    wxString pubspec;
    if (!root.empty()) {
        wxFile f(Join(root, "pubspec.yaml"));
        if (f.IsOpened()) f.ReadAll(&pubspec);
    }
    const bool flutter = pubspec.Contains("sdk: flutter") || pubspec.Contains("flutter:");
    if (flutter) {
        wxString exe;
        if (!Need(c.plan, "flutter", &exe)) return;
        c.plan.label = "Flutter";
        if (c.r.action == BuildAction::Compile) {
            c.plan.steps.push_back(Step("flutter analyze", Args({exe, "analyze"}), root));
            return;
        }
        wxString device = c.r.ps && !c.r.ps->flutterDevice.empty() ? c.r.ps->flutterDevice : wxString(DefaultFlutterDevice());
        wxArrayString a = Args({exe, "run", "-d", device});
        wxString rel = c.file.Mid(root.length() + 1);
        rel.Replace("\\", "/");
        if (rel != "lib/main.dart" && c.r.text.find("main(") != std::string::npos) {
            a.Add("-t");  // file aktif punya main() sendiri → jadikan target
            a.Add(c.file);
        }
        BuildStep s = Step("flutter run", a, root);
        s.failHint = "Device '" + device + "'. Ganti lewat Run › Flutter Device… (mis. chrome, macos, windows, "
                     "linux, atau id dari 'flutter devices'). Desktop perlu: flutter config --enable-<os>-desktop.";
        c.plan.steps.push_back(s);
        return;
    }
    wxString dart;
    if (!Need(c.plan, "dart", &dart)) return;
    c.plan.label = "Dart";
    const wxString cwd = root.empty() ? CwdFor(c) : root;
    BuildStep analyze = Step("dart analyze", Args({dart, "analyze", c.file}), cwd);
    if (c.r.action == BuildAction::Compile) {
        c.plan.steps.push_back(analyze);
        return;
    }
    if (c.r.action == BuildAction::CompileRun) c.plan.steps.push_back(analyze);
    c.plan.steps.push_back(Step("dart run", Args({dart, "run", c.file}), cwd));
}

// Opsi SSL klien mysql. MySQL 8 memakai --ssl-mode, klien MariaDB memakai --ssl +
// --ssl-verify-server-cert (yang selalu ikut memeriksa nama host).
void MysqlSsl(BuildStep& s, const SqlConn& conn, const wxString& exe, bool tunnel, wxString* note) {
    if (conn.ssl == SslMode::Off) return;
    SslMode m = conn.ssl;
    const bool maria = toolchains::IsMariaDbClient(exe);
    if (maria) {
        if (tunnel && m != SslMode::Required) {
            m = SslMode::Required;
            *note = "SSL: lewat SSH tunnel host-nya menjadi 127.0.0.1, sedangkan klien MariaDB selalu mencocokkan nama "
                    "host sertifikat — verifikasi sertifikat dilewati (koneksi tetap terenkripsi; server SSH sudah "
                    "terverifikasi).";
        }
        s.argv.Add("--ssl");
        s.argv.Add(m == SslMode::Required ? "--skip-ssl-verify-server-cert" : "--ssl-verify-server-cert");
    } else {
        if (tunnel && m == SslMode::VerifyIdentity) {
            m = SslMode::VerifyCa;
            *note = "SSL: lewat SSH tunnel host-nya menjadi 127.0.0.1, jadi nama host sertifikat tidak bisa dicocokkan — "
                    "dipakai verifikasi CA.";
        }
        s.argv.Add(m == SslMode::Required ? "--ssl-mode=REQUIRED"
                   : m == SslMode::VerifyCa ? "--ssl-mode=VERIFY_CA"
                                            : "--ssl-mode=VERIFY_IDENTITY");
    }
    if (!conn.sslCa.empty()) s.argv.Add("--ssl-ca=" + conn.sslCa);
    if (!conn.sslCert.empty()) s.argv.Add("--ssl-cert=" + conn.sslCert);
    if (!conn.sslKey.empty()) s.argv.Add("--ssl-key=" + conn.sslKey);
}

void PlanSql(Ctx& c) {
    const LangId dialect = c.r.doc->lang;
    const bool pg = dialect == LangId::PostgreSQL;
    if (c.r.action == BuildAction::Compile) {
        c.plan.info = "SQL tidak di-compile. F10 menjalankan seluruh file ke database, Ctrl+Enter menjalankan seleksi.";
        return;
    }
    const SqlConn& conn = c.r.ps->Conn(dialect);
    if (!conn.Configured()) {
        c.plan.needSqlConnection = true;
        c.plan.error = wxString::Format("Koneksi %s untuk proyek ini belum diatur.", pg ? "PostgreSQL" : "MySQL");
        return;
    }
    // SSH tunnel dibuka MainFrame lebih dulu; klien lalu tersambung ke port lokalnya.
    const bool tunnel = conn.ssh && c.r.sqlTunnelPort > 0;
    if (conn.ssh && !tunnel) {
        c.plan.error = "SSH tunnel belum terbuka.";
        return;
    }
    const wxString host = tunnel ? wxString("127.0.0.1") : conn.host;
    const wxString port = tunnel ? wxString::Format("%d", c.r.sqlTunnelPort) : conn.port;
    wxString pw;
    secrets::Load(c.r.ps->SecretService(dialect), &pw);
    wxString exe;
    if (!Need(c.plan, pg ? "psql" : "mysql", &exe)) return;
    c.plan.label = pg ? "PostgreSQL · psql" : "MySQL client";
    BuildStep s = Step(pg ? "psql" : "mysql", Args({exe}), CwdFor(c));
    if (!pg) {
        if (!pw.empty()) {
            // Password lewat file opsi sementara (izin 600), bukan argumen yang terlihat di daftar proses.
            // --defaults-extra-file harus menjadi argumen pertama.
            wxString cnf = wxFileName::CreateTempFileName(Join(paths::CacheDir(), "my"));
            wxFile f;
            if (f.Create(cnf, true, wxS_IRUSR | wxS_IWUSR)) {
                wxString esc = pw;
                esc.Replace("\\", "\\\\");
                esc.Replace("\"", "\\\"");
                f.Write("[client]\npassword=\"" + esc + "\"\n");
                f.Close();
                s.argv.Add("--defaults-extra-file=" + cnf);
                s.tempFiles.push_back(cnf);
            }
        }
        for (const wxString& a : {wxString("--table"), wxString("--show-warnings"), wxString("-h"), host,
                                  wxString("-P"), port, wxString("-u"), conn.user})
            s.argv.Add(a);
        MysqlSsl(s, conn, exe, tunnel, &c.plan.note);
        if (!conn.database.empty()) s.argv.Add(conn.database);
    } else {
        // Lewat tunnel: libpq menyambung ke hostaddr 127.0.0.1, tetapi sertifikat (verify-full)
        // tetap dicocokkan dengan nama host asli.
        if (tunnel) s.env["PGHOSTADDR"] = "127.0.0.1";
        for (const wxString& a : {wxString("-X"), wxString("-w"), wxString("-v"), wxString("ON_ERROR_STOP=1"),
                                  wxString("-h"), conn.host, wxString("-p"), port, wxString("-U"), conn.user})
            s.argv.Add(a);
        if (!conn.database.empty()) {
            s.argv.Add("-d");
            s.argv.Add(conn.database);
        }
        s.argv.Add("-f");
        s.argv.Add("-");
        if (!pw.empty()) s.env["PGPASSWORD"] = pw;
        if (conn.ssl != SslMode::Off) {
            s.env["PGSSLMODE"] = conn.ssl == SslMode::Required   ? "require"
                                 : conn.ssl == SslMode::VerifyCa ? "verify-ca"
                                                                 : "verify-full";
            if (!conn.sslCa.empty()) s.env["PGSSLROOTCERT"] = conn.sslCa;
            if (!conn.sslCert.empty()) s.env["PGSSLCERT"] = conn.sslCert;
            if (!conn.sslKey.empty()) s.env["PGSSLKEY"] = conn.sslKey;
        }
    }
    s.stdinData = c.r.text;
    s.errCtx.stdinFile = c.r.doc->path;
    s.errCtx.lineOffset = c.r.textStartLine;
    if (s.stdinData.empty() || s.stdinData.back() != '\n') s.stdinData.push_back('\n');
    c.plan.steps.push_back(s);
}

}  // namespace

BuildPlan MakeBuildPlan(const BuildRequest& r) {
    BuildPlan plan;
    const Document* d = r.doc;
    if (!d) {
        plan.error = "Tidak ada file yang aktif.";
        return plan;
    }
    const LangId lang = d->lang;
    if (lang == LangId::JSON) {
        plan.checkJson = true;
        return plan;
    }
    if (lang == LangId::YAML) {
        plan.checkYaml = true;
        return plan;
    }
    if (r.action == BuildAction::RunSelection && !IsSql(lang)) {
        plan.error = "Jalankan seleksi (Ctrl+Enter) hanya untuk file SQL.";
        return plan;
    }
    if (d->path.empty() && !IsSql(lang)) {
        plan.error = "Simpan file dulu sebelum di-compile/dijalankan.";
        return plan;
    }
    wxFileName fn(d->path);
    Ctx c{r, plan, d->path, fn.GetPath(), fn.GetName()};
    if (r.action == BuildAction::Serve && lang != LangId::PHP) {
        plan.error = "Serve (php -S) hanya untuk file PHP.";
        return plan;
    }
    switch (lang) {
        case LangId::Java: PlanJava(c); break;
        case LangId::Python: PlanPython(c); break;
        case LangId::PHP: PlanPhp(c); break;
        case LangId::JavaScript: PlanNode(c); break;
        case LangId::Shell: PlanShell(c); break;
        case LangId::Rust: PlanRust(c); break;
        case LangId::Dart: PlanDart(c); break;
        case LangId::MySQL:
        case LangId::PostgreSQL: PlanSql(c); break;
        case LangId::HTML:
            if (r.action == BuildAction::Compile) plan.info = "HTML tidak perlu di-compile — F10 membuka file di browser.";
            else plan.openUrl = wxFileName::FileNameToURL(fn);
            break;
        default:
            plan.error = wxString::Format("Tidak ada perintah compile/run untuk %s. Ganti bahasa lewat status bar bila perlu.",
                                          GetLang(lang).name);
            break;
    }
    return plan;
}
