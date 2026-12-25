#include "app/SelfTest.h"

#include "editor/EditorView.h"
#include "editor/Indent.h"
#include "lang/LineStyler.h"
#include "term/Shell.h"
#include "term/TermView.h"
#include "ui/ProjectTree.h"

#include <wx/crt.h>
#include <wx/evtloop.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>
#include <wx/utils.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <string>

namespace {

int g_fails = 0;

void Report(bool ok, const wxString& what) {
    if (!ok) ++g_fails;
    wxPrintf("[uji] %s %s\n", ok ? "ok   " : "GAGAL", what);
    fflush(stdout);
}

// Tab yang filenya diubah program lain: isi baru tampil, kursor dan posisi gulir tetap.
void TestReload(wxWindow* host, const wxString& dir) {
    const auto write = [](const wxString& path, int firstLine) {
        wxFile f(path, wxFile::write);
        for (int i = firstLine; i < firstLine + 400; ++i) f.Write(wxString::Format("baris %d dari file\n", i));
    };
    Document d;
    d.path = dir + wxFileName::GetPathSeparator() + "panjang.txt";
    write(d.path, 0);
    auto* ed = new EditorView(host);
    ed->SetSize(600, 300);
    wxString err;
    ed->Load(&d, &err);
    ed->GoToLine(205, 6);
    ed->SetFirstVisibleLine(200);
    write(d.path, 1000);
    ed->Load(&d, &err);
    Report(ed->GetLine(205).StartsWith("baris 1205") && ed->GetCurrentLine() == 205 &&
               ed->GetColumn(ed->GetCurrentPos()) == 6 && ed->GetFirstVisibleLine() == 200 && !d.modified,
           wxString::Format("muat ulang tab: kursor %d:%d, baris teratas %d", ed->GetCurrentLine(),
                            ed->GetColumn(ed->GetCurrentPos()), ed->GetFirstVisibleLine()));

    // File yang hanya bertambah: seleksi dan warna yang sudah ada tidak tersentuh.
    ed->Colourise(0, -1);
    ed->SetSelection(500, 700);
    const int old = ed->GetLength();
    wxFile(d.path, wxFile::write_append).Write("tambahan\n");
    ed->Load(&d, &err);
    Report(ed->GetLength() == old + 9 && ed->GetAnchor() == 500 && ed->GetCurrentPos() == 700 &&
               ed->GetEndStyled() == old && ed->GetFirstVisibleLine() == 200,
           "muat ulang file yang bertambah: seleksi dan warna tetap");

    // Isi acak, termasuk karakter multibyte dan ketiga jenis akhir baris: hasilnya harus sama persis dengan file.
    static const char* const kPieces[] = {"a", "b", "é", "è", "—", "😀", "😁", "\n", "\r\n", "\r", "ab ", "teks "};
    unsigned seed = 3;
    const auto next = [&seed](unsigned n) { return (seed = seed * 1103515245u + 12345u) / 65536 % n; };
    int wrong = 0;
    std::string text;
    for (int i = 0; i < 400; ++i) {
        size_t cut = next(static_cast<unsigned>(text.size()) + 1);  // sisipkan di sini, kadang ganti semuanya
        while (cut > 0 && cut < text.size() && (text[cut] & 0xC0) == 0x80) --cut;
        std::string added;
        const bool whole = next(4) == 0;
        for (unsigned k = whole ? next(30) : 1; k > 0; --k) added += kPieces[next(WXSIZEOF(kPieces))];
        text = whole ? added : text.substr(0, cut) + added + text.substr(cut);
        wxFile(d.path, wxFile::write).Write(text.data(), text.size());
        wrong += !ed->Load(&d, &err) || ed->RawText(0, ed->GetLength()) != text;
    }
    Report(wrong == 0, wxString::Format("muat ulang 400 isi acak (%d salah)", wrong));
    ed->FreeSciDoc(&d);

    // Skrip shell baru memakai LF di semua OS.
    Document s;
    s.path = dir + wxFileName::GetPathSeparator() + "baru.sh";
    wxFile(s.path, wxFile::write).Close();
    ed->Load(&s, &err);
    const bool fromTree = s.eol == wxSTC_EOL_LF && ed->GetEOLMode() == wxSTC_EOL_LF;
    ed->FreeSciDoc(&s);
    Document n;
    n.loaded = true;
    n.eol = wxSTC_EOL_CRLF;
    ed->ShowDoc(&n);
    ed->SetText("#!/bin/sh\r\necho a\r\n");
    ed->Save(&n, dir + wxFileName::GetPathSeparator() + "pasang", &err);
    Report(fromTree && n.eol == wxSTC_EOL_LF && ed->GetText() == "#!/bin/sh\necho a\n" &&
               FileSize(n.path) == 17,
           "skrip shell baru memakai LF");
    ed->FreeSciDoc(&n);
}

wxString Quoted(wxString s) {
    s.Replace("\n", "|");
    return s;
}

// Skrip shell: hasil ketikan (tiap baris diketik tanpa indent, Enter yang mengaturnya) dan hasil rapikan indent.
// Baris berawalan "~" berada di dalam string atau heredoc: isinya tidak boleh berubah.
void TestShellIndent(wxWindow* host, const wxString& dir) {
    static const char* const kTyped =
        "#!/bin/bash\n"
        "greet() {\n"
        "  local name=\"$1\"  # komentar {\n"
        "  if [ -z \"$name\" ]; then\n"
        "    echo \"kosong\"\n"
        "  elif [ \"$name\" = x ]\n"
        "  then\n"
        "    echo x\n"
        "  else\n"
        "    find . -name \"$name\" \\\n"
        "      -print |\n"
        "      sort\n"
        "    file \"$name\"\n"
        "  fi\n"
        "}\n"
        "\n"
        "for f in *.txt; do\n"
        "  case \"$f\" in\n"
        "    a*)\n"
        "      echo a\n"
        "      ;;\n"
        "    b* | c*) echo b ;;\n"
        "    *)\n"
        "      cat <<EOF\n"
        "~isi $f {\n"
        "~$f (\n"
        "~EOF\n"
        "      echo 'dua\n"
        "~      baris'\n"
        "      ;;\n"
        "  esac\n"
        "done\n"
        "arr=(\n"
        "  satu\n"
        "  dua)\n"
        "x=$(echo \"${f:-kosong}\" &&\n"
        "  ls {a,b})\n"
        "ls | while read -r y; do\n"
        "  if [[ $y == (a|b) ]]; then echo ya; fi\n"
        "  echo $((y + (2 * 3)))\n"
        "done | sort\n"
        "until false\n"
        "do\n"
        "  :\n"
        "done < daftar\n"
        "while read -r k; do\n"
        "  case $(uname -s) in\n"
        "    done) echo x ;;\n"
        "    fi | *)\n"
        "      echo y\n"
        "  esac\n"
        "done\n"
        "echo selesai\n";
    static const char* const kMessy =
        "case $1 in\n"
        "a) if x; then\n"
        "b\n"
        "fi\n"
        ";;\n"
        "# komentar\n"
        "(c)\n"
        "      d\n"
        "esac\n"
        "    if a &&\n"
        "       b; then\n"
        "c\n"
        "    fi\n"
        "f()\n"
        "{\n"
        "cat <<-X\n"
        "~\t  tetap\n"
        "~\tX\n"
        "a \"x\n"
        "~ y\" | while z; do\n"
        "w\n"
        "done\n"
        "}\n"
        "g\n";
    static const char* const kTidy =
        "case $1 in\n"
        "a) if x; then\n"
        "    b\n"
        "  fi\n"
        "  ;;\n"
        "# komentar\n"
        "(c)\n"
        "  d\n"
        "esac\n"
        "if a &&\n"
        "   b; then\n"
        "  c\n"
        "fi\n"
        "f()\n"
        "{\n"
        "  cat <<-X\n"
        "~\t  tetap\n"
        "~\tX\n"
        "  a \"x\n"
        "~ y\" | while z; do\n"
        "    w\n"
        "  done\n"
        "}\n"
        "g\n";
    // Sudah benar walau tidak lazim: "x"\ yang bersambung di kolom 0 adalah satu kata, "done)" adalah pola.
    static const char* const kKept =
        "_=_\\\n"
        "=begin\n"
        "SQL=\"$CLIENT \"\\\n"
        "\"$AUTH -h$HOST \"\\\n"
        "\"-P$PORT\"\n"
        "case $(uname -m) in\n"
        "x86_64) echo a ;;\n"
        "arm64) echo b ;;\n"
        "esac\n"
        "while read -r key; do\n"
        "  case ${key} in\n"
        "    # komentar\n"
        "    done)\n"
        "      if a; then\n"
        "        b\n"
        "      fi\n"
        "      ;;\n"
        "    if | then) c ;;\n"
        "  esac\n"
        "done |\n"
        "  sort\n"
        "case `uname` in\n"
        "# komentar\n"
        "*)\n"
        "  { a &&\n"
        "    b; } ||\n"
        "    {\n"
        "      c\n"
        "    } ||\n"
        "    d\n"
        "  ;;\n"
        "esac\n"
        "x=\"$(a \"$(b \"$(c \"$(d \"$(e \"$f\")\")\")\")\")\"\n"
        "for x\n"
        "in a b\n"
        "do\n"
        "  c\n"
        "done\n";
    static const char* const kGnu =
        "if a; then\n"
        "    if b; then\n"
        "\tcase $c in\n"
        "\t    d)\n"
        "\t\te\n"
        "\t\t;;\n"
        "\tesac\n"
        "    fi\n"
        "fi\n";
    const auto plain = [](wxString s) {
        s.Replace("~", "");
        return s;
    };
    Document d;
    d.path = dir + wxFileName::GetPathSeparator() + "skrip.sh";
    wxFile(d.path, wxFile::write).Close();
    auto* ed = new EditorView(host);
    wxString err;
    ed->Load(&d, &err);

    const wxString typed = plain(kTyped);
    for (const wxString& line : wxSplit(typed, '\n', '\0')) {
        const wxString text = wxString(line).Trim(false);
        for (size_t i = 0; i < text.length(); ++i) {
            ed->AddText(text.Mid(i, 1));
            indent::OnCharAdded(ed, &d, static_cast<int>(text[i].GetValue()));
        }
        if (ed->GetLineCount() < static_cast<int>(typed.Freq('\n')) + 1) ed->CmdKeyExecute(wxSTC_CMD_NEWLINE);
    }
    Report(ed->GetText() == typed, "indent skrip shell saat diketik");
    if (ed->GetText() != typed) wxPrintf("  %s\n  %s\n", Quoted(ed->GetText()), Quoted(typed));
    ed->Reindent();
    Report(ed->GetText() == typed, "rapikan indent: skrip yang sudah rapi tidak berubah");
    if (ed->GetText() != typed) wxPrintf("  %s\n  %s\n", Quoted(ed->GetText()), Quoted(typed));
    ed->SetText(plain(kMessy));
    ed->Reindent();
    Report(ed->GetText() == plain(kTidy), "rapikan indent skrip shell; string dan heredoc tidak tersentuh");
    if (ed->GetText() != plain(kTidy)) wxPrintf("  %s\n  %s\n", Quoted(ed->GetText()), Quoted(plain(kTidy)));
    ed->SetText(kKept);
    ed->Reindent();
    Report(ed->GetText() == kKept, "rapikan indent: kata yang bersambung, pola, dan rangkaian perintah tetap utuh");
    if (ed->GetText() != kKept) wxPrintf("  %s\n  %s\n", Quoted(ed->GetText()), Quoted(kKept));
    ed->FreeSciDoc(&d);

    // Gaya GNU: 8 kolom ditulis sebagai satu tab, sisanya spasi.
    Document g;
    g.path = dir + wxFileName::GetPathSeparator() + "configure";
    const std::string gnu = std::string("#!/bin/sh\n") + kGnu;
    wxFile(g.path, wxFile::write).Write(gnu.data(), gnu.size());
    ed->Load(&g, &err);
    const bool eight = g.useTabs && g.indent == 4 && ed->GetTabWidth() == 8 && ed->GetIndent() == 4;
    ed->Reindent();
    const bool kept = ed->RawText(0, ed->GetLength()) == gnu;
    for (int l = 0; l < ed->GetLineCount(); ++l) ed->SetLineIndentation(l, 0);
    ed->Reindent();
    // Tanpa indent, gaya polanya tidak terlihat lagi: "d)" menjadi sejajar dengan "case".
    Report(eight && kept && ed->GetLineIndentation(5) == 12 && ed->GetLineIndentation(9) == 0 &&
               ed->LineRaw(5) == "\t    e",
           "skrip gaya GNU: satu tab = 8 kolom");
    ed->FreeSciDoc(&g);
}

void TestComments(wxWindow* host, const wxString& dir) {
    struct Case {
        const char *file, *text, *commented;  // commented = nullptr: bahasa tanpa komentar
    };
    auto* ed = new EditorView(host);
    for (const Case& c : {Case{"k.sh", "if a; then\n\n  b\nfi", "# if a; then\n\n#   b\n# fi"},
                          Case{"k.md", "teks\n- butir", "<!-- teks\n- butir -->"}, Case{"k.log", "ERROR x", nullptr}}) {
        Document d;
        d.path = dir + wxFileName::GetPathSeparator() + c.file;
        wxFile(d.path, wxFile::write).Write(c.text, std::strlen(c.text));
        wxString err;
        ed->Load(&d, &err);
        ed->SelectAll();
        const bool can = ed->ToggleComment();
        const wxString once = ed->GetText();
        ed->SelectAll();
        ed->ToggleComment();
        Report(can == (c.commented != nullptr) && once == (c.commented ? c.commented : c.text) && ed->GetText() == c.text,
               wxString("toggle komentar ") + c.file);
        ed->FreeSciDoc(&d);
    }
}

// Markdown diwarnai ulang hanya di sekitar yang berubah. Setelah suntingan acak, hasilnya harus tetap sama
// dengan mewarnai seluruh isinya dari awal.
void TestMarkdownStyles(wxWindow* host, const wxString& dir) {
    static const char* const kPieces[] = {"\n", "\n\n", "```\n", "**", "`", "# a\n", "- b\n", "    c\n", "---\n", "teks ",
                                          "<!--", "-->", "| x |\n", "[a](b)", "> q\n", "===\n"};
    Document d;
    d.path = dir + wxFileName::GetPathSeparator() + "acak.md";
    wxFile(d.path, wxFile::write).Close();
    auto* ed = new EditorView(host);
    wxString err;
    ed->Load(&d, &err);
    unsigned seed = 7;
    const auto next = [&seed](int n) { return static_cast<int>((seed = seed * 1103515245u + 12345u) >> 16) % std::max(1, n); };
    int wrong = 0;
    for (int i = 0; i < 1500 && wrong == 0; ++i) {
        const int at = next(ed->GetLength() + 1);
        if (next(3) == 0) ed->DeleteRange(at, std::min(next(12), ed->GetLength() - at));
        else ed->InsertText(at, kPieces[next(static_cast<int>(WXSIZEOF(kPieces)))]);
        ed->Colourise(ed->GetEndStyled(), -1);
        const size_t len = static_cast<size_t>(ed->GetLength());
        const markdown::Coloured whole = markdown::Colour(ed->GetCharacterPointer(), len, 0, len, 0);
        for (size_t k = 0; k < len; ++k) wrong += ed->GetStyleAt(static_cast<int>(k)) != whole.styles[k];
        if (wrong) wxPrintf("  suntingan ke-%d: %s\n", i, Quoted(ed->GetText()));
    }
    Report(wrong == 0 && ed->GetLength() > 0, "warna Markdown setelah 1500 suntingan acak");
    ed->FreeSciDoc(&d);
}

// Contoh: "sub/{x.txt} a.txt*" — { } = folder terbuka, * = item terpilih.
wxString Dump(const ProjectTree* t, const wxTreeItemId& id) {
    wxString s;
    wxTreeItemIdValue cookie;
    for (wxTreeItemId c = t->GetFirstChild(id, cookie); c.IsOk(); c = t->GetNextChild(id, cookie)) {
        const bool dir = t->GetItemData(c) != nullptr;
        if (!s.empty()) s += " ";
        s += t->GetItemText(c);
        if (dir) s += "/";
        if (dir && t->IsExpanded(c) && t->GetChildrenCount(c, false)) s += "{" + Dump(t, c) + "}";
        if (t->IsSelected(c)) s += "*";
    }
    return s;
}

wxTreeItemId Child(const ProjectTree* t, const wxString& name) {
    wxTreeItemIdValue cookie;
    wxTreeItemId c = t->GetFirstChild(t->GetRootItem(), cookie);
    while (c.IsOk() && t->GetItemText(c) != name) c = t->GetNextChild(t->GetRootItem(), cookie);
    return c;
}

// File dibuat, diganti nama, atau dipindah keluar oleh program lain (Finder, Dolphin, Explorer).
void TestTree(wxWindow* host, const wxString& tmp) {
    const wxString sep(wxFileName::GetPathSeparator()), dir = tmp + sep + "proyek", out = tmp + sep + "luar";
    const auto touch = [&](const wxString& name) { wxFile(dir + sep + name, wxFile::write); };
    const auto mkdir = [&](const wxString& name) { wxFileName::Mkdir(dir + sep + name); };
    int moved = 0;
    const auto moveOut = [&](const wxString& name) {
        wxRenameFile(dir + sep + name, out + sep + wxString::Format("%d", ++moved));
    };
    wxFileName::Mkdir(dir);
    wxFileName::Mkdir(out);
    auto* t = new ProjectTree(host);
    const auto expect = [&](const wxString& what, const wxString& want) {
        wxMilliSleep(30);  // lewati ketelitian jam filesystem
        t->Poll();
        const wxString got = Dump(t, t->GetRootItem());
        Report(got == want, "tree, " + what + ": " + got + (got == want ? wxString() : "   seharusnya: " + want));
    };

    mkdir("beta");
    mkdir("Zeta");
    touch("a.txt");
    touch("m.txt");
    touch("beta" + sep + "isi.txt");
    t->SetRoot(dir);
    t->SelectItem(Child(t, "m.txt"));
    expect("awal", "beta/ Zeta/ a.txt m.txt*");
    t->Expand(Child(t, "beta"));
    expect("folder dibuka", "beta/{isi.txt} Zeta/ a.txt m.txt*");
    touch("B.txt");
    expect("file baru", "beta/{isi.txt} Zeta/ a.txt B.txt m.txt*");
    touch("beta" + sep + "baru.txt");
    mkdir("beta" + sep + "dalam");
    expect("file baru di subfolder", "beta/{dalam/ baru.txt isi.txt} Zeta/ a.txt B.txt m.txt*");
    wxRenameFile(dir + sep + "a.txt", dir + sep + "z.txt");
    moveOut("B.txt");
    mkdir("Alfa");
    expect("ganti nama, pindah, folder baru", "Alfa/ beta/{dalam/ baru.txt isi.txt} Zeta/ m.txt* z.txt");
    t->Expand(Child(t, "Zeta"));
    expect("folder kosong dibuka", "Alfa/ beta/{dalam/ baru.txt isi.txt} Zeta/ m.txt* z.txt");
    touch("Zeta" + sep + "satu.txt");
    expect("folder kosong terisi", "Alfa/ beta/{dalam/ baru.txt isi.txt} Zeta/{satu.txt} m.txt* z.txt");
    moveOut("Zeta" + sep + "satu.txt");
    expect("folder jadi kosong", "Alfa/ beta/{dalam/ baru.txt isi.txt} Zeta/ m.txt* z.txt");
    touch("Zeta" + sep + "dua.txt");
    expect("terisi lagi", "Alfa/ beta/{dalam/ baru.txt isi.txt} Zeta/{dua.txt} m.txt* z.txt");
    t->Collapse(Child(t, "beta"));
    touch("beta" + sep + "lagi.txt");
    t->Expand(Child(t, "beta"));
    expect("ditutup lalu dibuka", "Alfa/ beta/{dalam/ baru.txt isi.txt lagi.txt} Zeta/{dua.txt} m.txt* z.txt");
    moveOut("beta");
    expect("folder terbuka pergi", "Alfa/ Zeta/{dua.txt} m.txt* z.txt");
    t->SelectItem(t->GetRootItem());
    wxRenameFile(dir, dir + "2");
    expect("folder proyek hilang", "");
    wxRenameFile(dir + "2", dir);
    expect("folder proyek kembali", "Alfa/ Zeta/ m.txt z.txt");

    mkdir("banyak");
    const auto many = [&](const wxString& prefix) {
        for (int i = 0; i < 1500; ++i) touch(wxString::Format("banyak%s%04d%s.txt", sep, i, prefix));
    };
    many("a");
    t->RefreshTree();
    wxStopWatch sw;
    t->Expand(Child(t, "banyak"));
    const long open = sw.Time();
    many("b");  // nama barunya tersebar di antara yang lama
    wxMilliSleep(30);
    sw.Start();
    t->Poll();
    const long sync = sw.Time();
    const size_t count = t->GetChildrenCount(Child(t, "banyak"), false);
    t->Poll();
    t->Poll();
    sw.Start();
    for (int i = 0; i < 1000; ++i) t->Poll();
    Report(count == 3000, wxString::Format("tree, folder besar: buka 1500 file %ld ms, 1500 file baru %ld ms, "
                                           "cek tanpa perubahan %.1f µs", open, sync, sw.TimeInMicro().ToDouble() / 1000));
}

// Menunggu di loop kejadian sungguhan, jadi urutan pelayanannya sama dengan pemakaian biasa (Yield berbeda).
bool WaitFor(const std::function<bool()>& done, long ms) {
    wxEventLoop loop;
    wxStopWatch t;
    wxTimer tick;
    // Dipasang ulang setelah pemeriksaannya selesai: timer berulang yang jedanya lebih pendek daripada kerjanya selalu
    // siap, dan di GTK itu menutup jalan semua yang berprioritas lebih rendah (terminal, CallAfter).
    tick.Bind(wxEVT_TIMER, [&](wxTimerEvent&) {
        if (done() || t.Time() >= ms) loop.Exit();
        else tick.StartOnce(5);
    });
    tick.StartOnce(5);
    loop.Run();
    return done();
}

void Press(TermView* term, int key, bool control = false) {
    wxKeyEvent e(wxEVT_KEY_DOWN);
    e.m_keyCode = key;
#ifdef __WXOSX__
    e.SetRawControlDown(control);
#else
    e.SetControlDown(control);
#endif
    term->HandleWindowEvent(e);
}

// Shell sungguhan di terminal sungguhan (PTY / ConPTY): perintah awal, ketikan, ukuran jendela, dan keluar.
void TestTerminal(wxWindow* host, const wxString& dir) {
    auto* term = new TermView(host);
    term->SetSize(700, 300);
#ifdef __WXMSW__
    const wxString start = "set /a 40+2", size = "mode con", endless = "for /L %i in (1,0,2) do @echo deras";
#else
    const wxString start = "echo $((40+2))", size = "stty size", endless = "yes deras";
#endif
    const auto expect = [&](const wxString& what, const wxString& want) {
        wxStopWatch t;
        const bool ok = WaitFor([&] { return term->Text().Contains(want); }, 30000);
        Report(ok, wxString::Format("terminal, %s: \"%s\" setelah %ld ms", what, want, t.Time()));
        if (!ok) wxPrintf("----- layar -----\n%s\n-----------------\n", term->Text());
    };
    const auto type = [&](const wxString& line) {
        WaitFor([&] { return term->QuietFor() > 300; }, 10000);
        term->Paste(line);
        Press(term, WXK_RETURN);
    };
    term->Run(ShellCommand(start, dir));
    expect("perintah awal", "42");
    type("echo dua & echo tiga");
    expect("ketikan", "tiga");
    term->SetSize(900, 400);
    WaitFor([] { return false; }, 300);
    type(size);
    expect("ukuran", wxString::Format("%d", term->Columns()));

    // Keluaran tanpa henti selama 2 detik: tugas lain tetap dilayani, lalu Ctrl+C menghentikannya.
    long late = 0;
    wxStopWatch flood;
    wxTimer tick;
    tick.Bind(wxEVT_TIMER, [&](wxTimerEvent&) {
        const long now = flood.Time();
        host->CallAfter([&late, &flood, now] { late = std::max(late, flood.Time() - now); });
#ifdef __WXGTK__
        wxEventLoopBase::GetActive()->YieldFor(wxEVT_CATEGORY_CLIPBOARD);  // cara wx menunggu isi clipboard saat menempel
#endif
        if (now < 2000) return;
        tick.Stop();
        Press(term, 'C', true);
    });
    type(endless);
    flood.Start();
    tick.Start(100);
    const bool flowing = WaitFor([&] { return flood.Time() > 1000 && term->QuietFor() < 100; }, 5000);
    const bool stopped = WaitFor([&] { return !tick.IsRunning() && term->QuietFor() > 500; }, 20000);
    Report(flowing && stopped && late < 1000,
           wxString::Format("terminal, keluaran tanpa henti: tugas lain menunggu paling lama %ld ms, %s", late,
                            stopped ? "berhenti dengan Ctrl+C" : "TIDAK berhenti"));
#ifndef __WXMSW__
    // Layar penuh dibuka lalu ditutup dan masih ada keluaran sesudahnya, seperti claude.
    type("printf '\\033[?1049h\\033[?1049lsatu\\ndua\\ntiga\\n'");
#endif
    type("exit");
    expect("selesai", "Sesi selesai");
    Report(term->Text().Trim().EndsWith("memulai lagi]"), "terminal, pesan penutup di baris terakhir");
    Report(!term->Running(), "terminal, proses berakhir");
}

}  // namespace

bool TypeIntoTerminal(TermView* term, const wxString& script) {
    wxStopWatch typed;
    const auto quiet = [&](long ms) { return typed.Time() > ms && term->QuietFor() > ms; };
    WaitFor([&] { return term->Busy() && quiet(2500); }, 30000);  // shell siap, lalu CLI-nya selesai membuka layar
    for (const wxString& line : wxSplit(script, '\n', 0)) {
        term->Paste(line);
        typed.Start();
        WaitFor([&] { return quiet(200); }, 5000);
        Press(term, WXK_RETURN);
        typed.Start();
        WaitFor([&] { return quiet(2500); }, 60000);
    }
    return term->Running();
}

int RunComponentSelfTest(wxWindow* host) {
    // Folder uji ditinggal di folder sementara OS (isinya hanya file kosong).
    const wxString tmp = wxFileName::GetTempDir() + wxFileName::GetPathSeparator() +
                         wxString::Format("turboide-uji-%lu-%s", wxGetProcessId(), wxDateTime::Now().Format("%H%M%S"));
    wxFileName::Mkdir(tmp, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    TestReload(host, tmp);
    TestShellIndent(host, tmp);
    TestComments(host, tmp);
    TestMarkdownStyles(host, tmp);
    TestTree(host, tmp);
    TestTerminal(host, tmp);
    return g_fails;
}
