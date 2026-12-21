#include "git/Git.h"

#include "build/Toolchains.h"
#include "util/Argv.h"
#include "util/Askpass.h"
#include "util/Paths.h"
#include "util/ShellEnv.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/process.h>
#include <wx/stdpaths.h>
#include <wx/stream.h>

#include <set>

namespace git {
namespace {

std::string ReadSmall(const wxString& path, size_t max) {
    wxFile f;
    if (!wxFileName::FileExists(path) || !f.Open(path)) return {};
    std::string s(max, '\0');
    const auto n = f.Read(&s[0], max);
    s.resize(n > 0 ? static_cast<size_t>(n) : 0);
    return s;
}

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) ++a;
    return s.substr(a);
}

// Path dari git berupa byte UTF-8; nama file non-UTF-8 (jarang) tetap tampil.
wxString FromBytes(const std::string& s) {
    wxString w = wxString::FromUTF8(s.data(), s.size());
    if (w.empty() && !s.empty()) w = wxString(s.data(), wxConvISO8859_1, s.size());
    return w;
}

void ReadAll(wxInputStream* in, std::string* out) {
    if (!in) return;
    char buf[8192];
    for (;;) {
        in->Read(buf, sizeof buf);
        const size_t n = in->LastRead();
        if (n == 0) break;
        if (out) out->append(buf, n);
    }
}

// Konfigurasi git lewat environment (GIT_CONFIG_COUNT, git 2.31+; git lama
// mengabaikannya) supaya perintah yang tampil di Output tetap pendek: "$ git push".
void AddConfig(std::map<wxString, wxString>& env, const wxString& key, const wxString& value) {
    long n = 0;
    auto it = env.find("GIT_CONFIG_COUNT");
    if (it != env.end()) it->second.ToLong(&n);
    env[wxString::Format("GIT_CONFIG_KEY_%ld", n)] = key;
    env[wxString::Format("GIT_CONFIG_VALUE_%ld", n)] = value;
    env["GIT_CONFIG_COUNT"] = wxString::Format("%ld", n + 1);
}

wxString WriteTemp(const wxString& prefix, const std::string& content) {
    const wxString path =
        wxFileName::CreateTempFileName(paths::CacheSubdir("git") + wxFileName::GetPathSeparator() + prefix);
    if (path.empty()) return {};
    wxFile f(path, wxFile::write);
    f.Write(content.data(), content.size());
    return path;
}

}  // namespace

// --- repo ----------------------------------------------------------------------

wxString FindRoot(const wxString& startDir) {
    if (startDir.empty()) return {};
    wxFileName dir = wxFileName::DirName(startDir);
    dir.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    for (int guard = 0; guard < 256; ++guard) {
        const wxString d = dir.GetPath();
        const wxString dotgit = wxFileName(d, ".git").GetFullPath();
        if (wxFileName::DirExists(dotgit) || wxFileName::FileExists(dotgit)) return d;
        if (dir.GetDirCount() == 0) break;
        dir.RemoveLastDir();
    }
    return {};
}

wxString GitDir(const wxString& root) {
    if (root.empty()) return {};
    const wxString dotgit = wxFileName(root, ".git").GetFullPath();
    if (wxFileName::DirExists(dotgit)) return dotgit;
    // Worktree/submodule: berkas ".git" berisi "gitdir: <path>".
    const std::string s = Trim(ReadSmall(dotgit, 4096));
    if (s.rfind("gitdir:", 0) != 0) return {};
    wxFileName fn = wxFileName::DirName(FromBytes(Trim(s.substr(7))));
    if (!fn.IsAbsolute()) fn.MakeAbsolute(root);
    fn.Normalize(wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE);
    return wxFileName::DirExists(fn.GetPath()) ? fn.GetPath() : wxString();
}

wxString Head::Label() const {
    if (!branch.empty()) return branch;
    if (!sha.empty()) return "(detached " + sha.Left(7) + ")";
    return {};
}

Head ReadHead(const wxString& root) {
    Head h;
    const wxString gd = GitDir(root);
    if (gd.empty()) return h;
    const std::string s = Trim(ReadSmall(wxFileName(gd, "HEAD").GetFullPath(), 4096));
    if (s.rfind("ref: ", 0) == 0) {
        std::string ref = Trim(s.substr(5));
        const std::string heads = "refs/heads/";
        if (ref.rfind(heads, 0) == 0) ref = ref.substr(heads.size());
        h.branch = FromBytes(ref);
        h.ok = !h.branch.empty();
    } else if (s.size() >= 40 && s.find_first_not_of("0123456789abcdef") >= 40) {
        h.sha = FromBytes(s.substr(0, 40));
        h.ok = true;
    }
    return h;
}

// --- keluaran git ------------------------------------------------------------------

bool Change::Conflict() const { return x == 'U' || y == 'U' || (x == 'A' && y == 'A') || (x == 'D' && y == 'D'); }

wxString Change::Label() const {
    if (Conflict()) return "conflict";
    if (Untracked()) return "baru";
    switch (y != ' ' ? y : x) {
        case 'M': return "ubah";
        case 'A': return "baru";
        case 'D': return "hapus";
        case 'R': return "rename";
        case 'C': return "salin";
        case 'T': return "tipe";
    }
    return wxString(wxUniChar(y != ' ' ? y : x));
}

std::vector<Change> ParseStatusZ(const std::string& out) {
    std::vector<Change> r;
    size_t i = 0;
    auto next = [&]() {
        size_t end = out.find('\0', i);
        if (end == std::string::npos) end = out.size();
        std::string field = out.substr(i, end - i);
        i = end + 1;
        return field;
    };
    while (i < out.size()) {
        const std::string e = next();
        if (e.size() < 4 || e[2] != ' ') continue;  // "XY path"
        Change c;
        c.x = e[0];
        c.y = e[1];
        c.path = FromBytes(e.substr(3));
        if (c.x == 'R' || c.x == 'C') c.orig = FromBytes(next());  // -z: "R  baru\0lama\0"
        r.push_back(c);
    }
    return r;
}

std::vector<Branch> ParseRefs(const std::string& out) {
    std::vector<Branch> r;
    size_t pos = 0;
    while (pos < out.size()) {
        size_t nl = out.find('\n', pos);
        if (nl == std::string::npos) nl = out.size();
        const std::string line = out.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        const size_t t2 = line.find('\t', t1 + 1);
        const std::string ref = line.substr(0, t1);
        const std::string head = line.substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1);
        const std::string up = t2 == std::string::npos ? std::string() : Trim(line.substr(t2 + 1));
        Branch b;
        if (ref.rfind("refs/heads/", 0) == 0) {
            b.name = FromBytes(ref.substr(11));
            b.current = head == "*";
            b.upstream = FromBytes(up);
        } else if (ref.rfind("refs/remotes/", 0) == 0) {
            b.name = FromBytes(ref.substr(13));
            b.remote = true;
            if (b.name.EndsWith("/HEAD")) continue;  // penunjuk simbolik, bukan branch
        } else {
            continue;
        }
        if (!b.name.empty()) r.push_back(b);
    }
    return r;
}

std::vector<Branch> RemoteOnly(const std::vector<Branch>& all) {
    std::set<wxString> locals, tracked;
    for (const Branch& b : all)
        if (!b.remote) {
            locals.insert(b.name);
            if (!b.upstream.empty()) tracked.insert(b.upstream);
        }
    std::vector<Branch> r;
    for (const Branch& b : all) {
        if (!b.remote || tracked.count(b.name)) continue;
        if (locals.count(b.name.AfterFirst('/'))) continue;  // "origin/x" sudah ada sebagai x
        r.push_back(b);
    }
    return r;
}

namespace {
std::vector<std::string> Lines(const std::string& out) {
    std::vector<std::string> r;
    size_t pos = 0;
    while (pos < out.size()) {
        size_t nl = out.find('\n', pos);
        if (nl == std::string::npos) nl = out.size();
        std::string line = out.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        r.push_back(line);
        pos = nl + 1;
    }
    return r;
}
std::vector<std::string> Fields(const std::string& s) {
    std::vector<std::string> r;
    size_t pos = 0;
    for (;;) {
        const size_t sep = s.find('\x1f', pos);
        r.push_back(s.substr(pos, sep == std::string::npos ? std::string::npos : sep - pos));
        if (sep == std::string::npos) break;
        pos = sep + 1;
    }
    return r;
}
}  // namespace

std::vector<LogLine> ParseGraphLog(const std::string& out) {
    std::vector<LogLine> r;
    for (const std::string& line : Lines(out)) {
        LogLine l;
        const size_t sep = line.find('\x1f');
        if (sep == std::string::npos) {
            if (line.find_first_not_of(' ') == std::string::npos) continue;
            l.graph = FromBytes(line);
        } else {
            l.graph = FromBytes(line.substr(0, sep));
            const std::vector<std::string> f = Fields(line.substr(sep + 1));
            if (f.size() < 5) continue;
            l.hash = FromBytes(f[0]);
            l.refs = FromBytes(f[1]);
            l.subject = FromBytes(f[2]);
            l.author = FromBytes(f[3]);
            l.when = FromBytes(f[4]);
        }
        r.push_back(l);
    }
    return r;
}

wxString PrettyGraph(const wxString& graph) {
    wxString g = graph;
    g.Replace("*", wxString::FromUTF8("\xE2\x97\x8F"));  // ●
    g.Replace("|", wxString::FromUTF8("\xE2\x94\x82"));  // │
    return g;
}

std::vector<RefLogLine> ParseReflog(const std::string& out) {
    std::vector<RefLogLine> r;
    for (const std::string& line : Lines(out)) {
        const std::vector<std::string> f = Fields(line);
        if (f.size() < 3 || f[0].empty()) continue;
        RefLogLine l;
        l.hash = FromBytes(f[0]);
        l.action = FromBytes(f[1]);
        // %gd dengan --date=relative: "HEAD@{2 hours ago}" → ambil isi kurung kurawal
        const size_t a = f[2].find("@{"), b = f[2].rfind('}');
        l.when = a != std::string::npos && b != std::string::npos && b > a + 2 ? FromBytes(f[2].substr(a + 2, b - a - 2))
                                                                               : FromBytes(f[2]);
        r.push_back(l);
    }
    return r;
}

wxString RepoNameFromUrl(const wxString& url) {
    wxString s = url;
    s.Trim().Trim(false);
    while (s.EndsWith("/") || s.EndsWith("\\")) s.RemoveLast();
    if (s.Lower().EndsWith(".git")) s.RemoveLast(4);
    const size_t p = s.find_last_of("/\\:");
    return p == wxString::npos ? s : s.Mid(p + 1);
}

std::vector<wxString> SplitNul(const std::string& out) {
    std::vector<wxString> r;
    size_t pos = 0;
    while (pos < out.size()) {
        size_t end = out.find('\0', pos);
        if (end == std::string::npos) end = out.size();
        if (end > pos) r.push_back(FromBytes(out.substr(pos, end - pos)));
        pos = end + 1;
    }
    return r;
}

int FirstConflictLine(const wxString& file) {
    const std::string s = ReadSmall(file, 32u << 20);
    int line = 1;
    size_t pos = 0;
    while (pos < s.size()) {
        if (s.compare(pos, 8, "<<<<<<< ") == 0 || s.compare(pos, 8, "<<<<<<<\n") == 0) return line;
        const size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) break;
        pos = nl + 1;
        ++line;
    }
    return 0;
}

// --- menjalankan git -----------------------------------------------------------------

wxString Exe() { return toolchains::Find("git"); }

std::map<wxString, wxString> Env() {
    std::map<wxString, wxString> env = AskpassEnv();  // username/token HTTPS, passphrase SSH → dialog turboIDE
    env["GIT_EDITOR"] = "true";              // merge commit memakai pesan bawaan, tanpa editor
    env["GIT_MERGE_AUTOEDIT"] = "no";
    env["GIT_PAGER"] = "cat";
    env["GIT_LITERAL_PATHSPECS"] = "1";      // nama file seperti "a[1].txt" bukan pola glob
    AddConfig(env, "core.quotePath", "false");  // nama file non-ASCII tampil apa adanya
    return env;
}

int Query(const wxString& root, const std::vector<wxString>& args, std::string* out, std::string* err) {
    const wxString exe = Exe();
    if (exe.empty()) return -1;
    wxArrayString argv;
    argv.Add(exe);
    for (const wxString& a : args) argv.Add(a);
    std::map<wxString, wxString> extra = Env();
    extra["GIT_OPTIONAL_LOCKS"] = "0";  // status tidak mengambil index.lock
    wxExecuteEnv env;
    env.cwd = root;
    env.env = shellenv::ChildEnv(extra);
    auto* proc = new wxProcess;  // seperti wxExecute(cmd, output): heap, dihapus setelah dibaca
    proc->Redirect();
    long rc;
    {
        wxLogNull quiet;
        rc = ExecArgv(argv, wxEXEC_SYNC | wxEXEC_NOEVENTS | wxEXEC_NODISABLE | wxEXEC_HIDE_CONSOLE, proc, &env);
    }
    ReadAll(proc->GetInputStream(), out);
    ReadAll(proc->GetErrorStream(), err);
    delete proc;
    return static_cast<int>(rc);
}

// --- rencana langkah ---------------------------------------------------------------

BuildStep Step(const wxString& title, const wxString& cwd, const std::vector<wxString>& args) {
    BuildStep s;
    s.title = title;
    const wxString exe = Exe();
    s.argv.Add(exe.empty() ? wxString("git") : exe);
    for (const wxString& a : args) s.argv.Add(a);
    s.cwd = cwd;
    s.env = Env();
    return s;
}

std::vector<BuildStep> PlanInit(const wxString& dir, const wxString& branch, const wxString& remoteUrl) {
    std::vector<BuildStep> steps;
    BuildStep init = Step("git init", dir, {"init"});
    if (!branch.empty()) AddConfig(init.env, "init.defaultBranch", branch);
    steps.push_back(init);
    if (!remoteUrl.empty())
        for (BuildStep& s : PlanAddRemote(dir, remoteUrl)) steps.push_back(s);
    return steps;
}

std::vector<BuildStep> PlanClone(const wxString& url, const wxString& dest) {
    // "--": URL yang diawali "-" tidak bisa dibaca sebagai opsi git.
    return {Step("git clone", wxFileName(dest).GetPath(), {"clone", "--", url, dest})};
}

std::vector<BuildStep> PlanIdentity(const wxString& root, const wxString& name, const wxString& email) {
    return {Step("git config", root, {"config", "--global", "user.name", name}),
            Step("git config", root, {"config", "--global", "user.email", email})};
}

std::vector<BuildStep> PlanCommit(const wxString& root, const std::vector<wxString>& paths, const wxString& message) {
    std::string msg = message.utf8_string();
    if (msg.empty() || msg.back() != '\n') msg.push_back('\n');
    const wxString msgFile = WriteTemp("msg", msg);
    std::vector<BuildStep> steps;
    BuildStep commit = Step("git commit", root, {"commit", "-F", msgFile});
    commit.tempFiles.push_back(msgFile);
    if (paths.empty()) {
        steps.push_back(Step("git add", root, {"add", "-A"}));
    } else {
        // Hanya file yang dicentang; daftar lewat file (tanpa batas panjang command line).
        std::string list;
        for (const wxString& p : paths) {
            list += p.utf8_string();
            list.push_back('\0');
        }
        const wxString listFile = WriteTemp("paths", list);
        const wxString from = "--pathspec-from-file=" + listFile;
        steps.push_back(Step("git add", root, {"add", "-A", from, "--pathspec-file-nul"}));
        commit.argv.Add(from);
        commit.argv.Add("--pathspec-file-nul");
        commit.tempFiles.push_back(listFile);
    }
    commit.failHint = "Belum ada yang berubah, atau nama/email git belum diatur? Lihat pesan di atas.";
    steps.push_back(commit);
    return steps;
}

std::vector<BuildStep> PlanAddRemote(const wxString& root, const wxString& url) {
    return {Step("git remote add", root, {"remote", "add", "--", "origin", url})};
}

std::vector<BuildStep> PlanPush(const wxString& root, const wxString& remote, const wxString& branch,
                                bool setUpstream) {
    BuildStep s = setUpstream ? Step("git push", root, {"push", "-u", remote, branch}) : Step("git push", root, {"push"});
    s.failHint = "Ditolak (rejected)? Pull dulu, lalu Push lagi. Gagal login? Lihat README › Git.";
    return {s};
}

std::vector<BuildStep> PlanPull(const wxString& root, bool explicitMerge) {
    std::vector<wxString> args = {"pull", "--no-edit"};
    if (explicitMerge) args.push_back("--no-rebase");  // git baru menolak pull tanpa strategi
    BuildStep s = Step("git pull", root, args);
    s.failHint = "Conflict? Perbaiki bagian <<<<<<< di file yang ditandai, simpan, lalu Commit.";
    return {s};
}

std::vector<BuildStep> PlanSwitch(const wxString& root, const wxString& name, SwitchKind kind) {
    std::vector<wxString> args = {"switch"};
    if (kind == SwitchKind::TrackRemote) args.push_back("--track");
    if (kind == SwitchKind::Create) args.push_back("-c");
    args.push_back(name);
    BuildStep s = Step("git switch", root, args);
    s.failHint = "Ada perubahan yang belum di-commit dan bentrok? Commit dulu, lalu pindah branch.";
    return {s};
}

}  // namespace git
