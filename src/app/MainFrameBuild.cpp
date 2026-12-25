// Bagian MainFrame untuk compile/run, cek JSON/YAML, dan jembatan ke AI box.
#include "app/MainFrame.h"

#include "ai/ApiBackend.h"
#include "ai/ChatBox.h"
#include "app/Ids.h"
#include "app/SelfTest.h"
#include "build/Runner.h"
#include "build/SshTunnel.h"
#include "editor/EditorView.h"
#include "term/TermView.h"
#include "ui/Dialogs.h"
#include "ui/FlatToolBar.h"
#include "ui/OutputPanel.h"
#include "ui/ProjectTree.h"
#include "ui/StatusBar.h"
#include "util/Json.h"
#include "util/Platform.h"

#include <wx/crt.h>
#include <wx/filename.h>
#include <wx/utils.h>
#include <algorithm>
#include <memory>
#include <string>

void MainFrame::DoBuild(BuildAction action) {
    if (m_runner->Running() || m_gitBusy || m_tunnels->Opening()) {
        m_status->SetMessage("Masih ada proses berjalan — tekan Stop dulu.", StatusBar::ToneError);
        return;
    }
    Document* d = Active();
    if (!d) {
        m_status->SetMessage("Tidak ada file yang aktif.", StatusBar::ToneError);
        return;
    }
    m_status->ClearTransient();  // setiap aksi baru mengganti pesan sebelumnya
    const bool fileless = IsSql(d->lang) || d->lang == LangId::JSON || d->lang == LangId::YAML;
    if ((d->modified && !d->path.empty()) || (d->path.empty() && !fileless)) {
        if (!Save(d, false)) return;  // seperti Dev-C++: simpan otomatis sebelum compile
    }

    BuildRequest r;
    r.action = action;
    r.doc = d;
    r.projectDir = m_projectDir;
    r.ps = &m_ps;
    if (action == BuildAction::RunSelection) {
        int a = m_editor->GetSelectionStart(), b = m_editor->GetSelectionEnd();
        if (a == b) {  // tanpa seleksi: jalankan baris kursor
            int line = m_editor->GetCurrentLine();
            a = m_editor->PositionFromLine(line);
            b = m_editor->GetLineEndPosition(line);
        }
        r.text = m_editor->RawText(a, b);
        r.textStartLine = m_editor->LineFromPosition(a);
    } else {
        r.text = m_editor->RawText(0, m_editor->GetLength());
    }

    // SQL lewat SSH tunnel: buka tunnel dulu (async, bisa menanyakan passphrase), lalu ulangi.
    m_lastTunnel.clear();
    if (IsSql(d->lang) && action != BuildAction::Compile && m_ps.Conn(d->lang).Configured() && m_ps.Conn(d->lang).ssh) {
        const TunnelSpec spec = TunnelSpec::From(m_ps.Conn(d->lang));
        if (spec.sshHost.empty()) {
            m_status->SetMessage("Isi server SSH di Run › Koneksi Database.", StatusBar::ToneError);
            return;
        }
        const int port = m_tunnels->ReadyPort(spec);
        if (port <= 0) {
            ShowPane(m_output, true);
            m_output->Clear();
            m_output->Info("▶ SSH tunnel · " + spec.Label(), kOutInfo);
            m_status->SetMessage("Membuka SSH tunnel…", StatusBar::ToneBusy);
            m_toolbar->EnableTool(ID_STOP, true);
            m_tunnels->Open(spec, [this, action](bool ok, int, const wxString& err) {
                m_toolbar->EnableTool(ID_STOP, false);
                if (!ok) {
                    m_output->Info("✘ SSH tunnel gagal: " + err, kOutFail);
                    m_status->SetMessage("✘ SSH tunnel gagal — lihat Output", StatusBar::ToneError);
                    return;
                }
                DoBuild(action);  // tunnel siap: lanjutkan run (dipanggil setelah loop timer tunnel)
            });
            return;
        }
        r.sqlTunnelPort = port;
        m_lastTunnel = spec.Key();
        m_tunnelLabel = wxString::Format("↔ lewat SSH tunnel %s (127.0.0.1:%d)", spec.Label(), port);
    }

    BuildPlan plan = MakeBuildPlan(r);
    m_lastPlanFailed = !plan.error.empty();
    ShowPane(m_output, true);
    if (plan.needSqlConnection) {
        m_output->Info(plan.error, kOutInfo);
        if (ShowSqlDialog(this, &m_ps, d->lang)) {
            m_editor->sqlFallback = m_ps.sqlDefault;
            CallAfter([this, action] { DoBuild(action); });
        }
        return;
    }
    if (!plan.error.empty()) {
        m_output->Info(plan.error, kOutFail);
        m_status->SetMessage(plan.error.BeforeFirst('\n'), StatusBar::ToneError);
        return;
    }
    if (!plan.info.empty()) {
        m_output->Info(plan.info, kOutInfo);
        m_status->SetMessage(plan.info);
        return;
    }
    if (!plan.openUrl.empty()) {
        const bool ok = wxLaunchDefaultBrowser(plan.openUrl);
        m_output->Info((ok ? "Dibuka di browser: " : "Gagal membuka browser: ") + plan.openUrl, ok ? kOutOk : kOutFail);
        m_status->SetMessage(ok ? "✔ Dibuka di browser: " + d->Name() : wxString("✘ Gagal membuka browser"),
                             ok ? StatusBar::ToneOk : StatusBar::ToneError);
        return;
    }
    if (plan.checkJson || plan.checkYaml) {
        RunInternalCheck(plan, d, r.text);
        return;
    }
    m_output->Clear();
    m_editor->ClearErrorMarks();
    m_output->Info("▶ " + plan.label + " — " + d->Name(), kOutInfo);
    if (!m_lastTunnel.empty()) m_output->Info(m_tunnelLabel, kOutInfo);
    if (!plan.note.empty()) m_output->Info(plan.note, kOutInfo);
    m_status->SetMessage("Menjalankan " + plan.label + "…", StatusBar::ToneBusy);
    m_toolbar->EnableTool(ID_STOP, true);
    m_runner->Run(std::move(plan.steps), [this](bool ok) { OnBuildFinished(ok); });
}

void MainFrame::OnBuildFinished(bool ok) {
    m_toolbar->EnableTool(ID_STOP, false);
    if (!ok && !m_lastTunnel.empty()) {  // query gagal lewat tunnel: pesan ssh membantu diagnosis
        const std::string sshErr = m_tunnels->RecentErrors(m_lastTunnel);
        if (!sshErr.empty()) m_output->Info("ssh: " + wxString::FromUTF8(sshErr), kOutInfo);
    }
    CheckExternalChanges();  // program yang dijalankan bisa mengubah file yang sedang terbuka
    int marked = 0;
    if (Document* d = Active()) {
        for (const ErrorLoc& e : m_output->Errors())
            if (!d->path.empty() && wxFileName(e.file).SameAs(wxFileName(d->path)) && !e.warning) {
                m_editor->MarkError(e.line - 1);
                ++marked;
            }
    }
    if (ok) m_status->SetMessage("✔ Selesai", StatusBar::ToneOk);
    else if (!m_output->Errors().empty())
        m_status->SetMessage(wxString::Format("✘ Gagal — %zu error (klik baris merah di Output)", m_output->Errors().size()),
                             StatusBar::ToneError);
    else m_status->SetMessage("✘ Gagal / dihentikan", StatusBar::ToneError);
    (void)marked;
    if (!m_selfBuild.empty()) FinishBuildSelfTest(ok);
}

void MainFrame::RunInternalCheck(const BuildPlan& plan, Document* d, const std::string& text) {
    m_output->Clear();
    m_editor->ClearErrorMarks();
    int errors = 0;
    auto report = [&](int line, int col, const wxString& msg) {
        ErrorLoc loc;
        loc.file = d->path;
        loc.line = line;
        loc.col = col;
        wxString shown = wxString::Format("%s:%d:%d: error: %s", d->Name(), line, col, msg);
        m_output->AppendLine(shown.utf8_string(), kOutLinkErr, d->path.empty() ? nullptr : &loc);
        m_editor->MarkError(line - 1);
        ++errors;
    };
    if (plan.checkJson) {
        const bool lenient = wxFileName(d->path).GetExt().Lower() == "jsonc";
        json::Check c = json::Validate(text, lenient);
        if (c.ok) {
            m_output->Info("✔ JSON valid · " + d->Name(), kOutOk);
        } else {
            int line = 1, col = 1;
            for (size_t i = 0; i < c.pos && i < text.size(); ++i) {
                if (text[i] == '\n') { ++line; col = 1; }
                else if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) ++col;
            }
            report(line, col, wxString::FromUTF8(c.message));
            m_editor->GoToLine(line - 1, col - 1);
        }
    } else {
        // YAML melarang tab untuk indentasi; validasi penuh butuh parser YAML (sengaja tidak dibundel).
        int line = 1;
        size_t start = 0;
        while (start <= text.size() && errors < 50) {
            size_t end = text.find('\n', start);
            if (end == std::string::npos) end = text.size();
            for (size_t i = start; i < end && (text[i] == ' ' || text[i] == '\t'); ++i)
                if (text[i] == '\t') {
                    report(line, static_cast<int>(i - start) + 1, "tab dipakai untuk indentasi (YAML hanya boleh spasi)");
                    break;
                }
            if (end == text.size()) break;
            start = end + 1;
            ++line;
        }
        if (errors == 0) m_output->Info("✔ YAML: indentasi valid (spasi, tanpa tab) · " + d->Name(), kOutOk);
    }
    m_status->SetMessage(errors ? wxString::Format("✘ %d masalah", errors) : wxString("✔ Valid"),
                         errors ? StatusBar::ToneError : StatusBar::ToneOk);
}

void MainFrame::JumpTo(const ErrorLoc& loc) {
    if (loc.file.empty()) return;
    if (!OpenFile(loc.file, loc.line, loc.col)) return;
    m_editor->MarkError(loc.line - 1);
    m_editor->SetFocus();
}

void MainFrame::SetJavaTool(JavaTool tool) {
    m_ps.javaTool = tool;
    m_ps.Save();
    SyncMenuChecks();
    m_status->SetMessage(wxString("Java build tool: ") + JavaToolName(tool));
}

// --- AiHost -------------------------------------------------------------------

wxString MainFrame::AiActiveFileName() { return Active() ? Active()->Name() : wxString(); }

std::string MainFrame::AiActiveFileText(size_t maxBytes, wxString* lang) {
    Document* d = Active();
    if (!d) return {};
    if (lang) *lang = GetLang(d->lang).name;
    const int len = m_editor->GetLength();
    std::string text = m_editor->RawText(0, std::min<int>(len, static_cast<int>(maxBytes)));
    if (static_cast<size_t>(len) > maxBytes) text += "\n… (dipotong)";
    return text;
}

std::string MainFrame::AiSelection() {
    if (!Active()) return {};
    int a = m_editor->GetSelectionStart(), b = m_editor->GetSelectionEnd();
    return m_editor->RawText(a, std::min(b, a + 100 * 1024));
}

bool MainFrame::AiSelectedLines(int* first, int* last) {
    const int a = m_editor->GetSelectionStart(), b = m_editor->GetSelectionEnd();
    if (!Active() || a == b) return false;
    *first = m_editor->LineFromPosition(a) + 1;
    // Seleksi yang berakhir di awal baris tidak memuat baris itu.
    *last = std::max(*first, m_editor->LineFromPosition(b) + (m_editor->GetColumn(b) > 0 ? 1 : 0));
    return true;
}

bool MainFrame::AiSaveActiveFile(wxString* path) {
    Document* d = Active();
    if (!d || (d->modified && !d->path.empty() && !Save(d, false))) return false;
    *path = d->path;
    return true;
}

wxString MainFrame::AiWorkDir() {
    if (!m_projectDir.empty()) return m_projectDir;
    if (Active() && !Active()->path.empty()) return wxFileName(Active()->path).GetPath();
    return wxGetHomeDir();
}

void MainFrame::AiInsertCode(const wxString& code, bool replaceSelection) {
    if (!Active()) NewDocument();
    if (replaceSelection) m_editor->ReplaceSelection(code);
    else m_editor->InsertText(m_editor->GetCurrentPos(), code);
    m_editor->SetFocus();
}

void MainFrame::AiOpenFile(const wxString& path, int line) {
    if (wxFileName::DirExists(path)) platform::RevealInFileManager(path);
    else OpenFile(path, line);
}

void MainFrame::AiNotify(const wxString& text) { m_status->SetMessage(text); }

ApiBackend* MainFrame::AiApi() {
    if (!m_api) m_api = std::make_unique<ApiBackend>();
    return m_api.get();
}

// --- uji memori (dipakai CI) --------------------------------------------------

void MainFrame::StartMemorySelfTest(long limitMb) {
    m_selfTestLimit = limitMb > 0 ? limitMb : 40;
    m_selfTestTimer.SetOwner(this);
    m_selfTestTimer.StartOnce(2500);
}

void MainFrame::StartScreenshot(const wxString& pngPath, bool now) {
    m_shotPath = pngPath;
    if (!now) return;
    if (m_selfTestLimit == 0) m_selfTestLimit = 100000;  // pakai jalur keluar self-test, tanpa batas RAM
    m_selfTestTimer.SetOwner(this);
    m_selfTestTimer.StartOnce(2500);
}

void MainFrame::StartBuildSelfTest(const wxString& action, const wxString& stdinText) {
    m_selfBuild = action;
    m_selfStdin = stdinText;
    if (m_selfTestLimit == 0) m_selfTestLimit = 100000;  // OnClose tanpa dialog konfirmasi
    m_selfBuildTimer.SetOwner(this);
    auto started = std::make_shared<bool>(false);
    Bind(wxEVT_TIMER, [this, started](wxTimerEvent& e) {
        if (&e.GetTimer() != &m_selfBuildTimer) { e.Skip(); return; }
        if (m_selfBuild.empty()) return;  // sudah selesai
        if (m_tunnels->Opening()) {  // SQL lewat SSH: tunggu tunnel; run dimulai sendiri setelah siap
            m_selfBuildTimer.StartOnce(500);
            return;
        }
        if (m_runner->Running()) {  // fase 2: kirim stdin ke program yang sedang berjalan
            if (!m_selfStdin.empty()) m_runner->SendInput(m_selfStdin);
            return;
        }
        if (*started) {  // sudah dijalankan dan tidak ada lagi yang berjalan (mis. tunnel gagal)
            FinishBuildSelfTest(false);
            return;
        }
        *started = true;
        BuildAction a = m_selfBuild == "compile" ? BuildAction::Compile
                        : m_selfBuild == "compilerun" ? BuildAction::CompileRun
                        : m_selfBuild == "selection" ? BuildAction::RunSelection : BuildAction::Run;
        DoBuild(a);
        if (m_runner->Running() || m_tunnels->Opening()) m_selfBuildTimer.StartOnce(2500);
        else FinishBuildSelfTest(m_output->Errors().empty() && !m_lastPlanFailed);
    });
    m_selfBuildTimer.StartOnce(800);
}

void MainFrame::FinishBuildSelfTest(bool ok) {
    if (!m_shotPath.empty()) {
        Update();
        platform::SnapshotWindow(this, m_shotPath);
        m_shotPath.clear();
    }
    wxString text = m_output->Text();
    for (const ErrorLoc& e : m_output->Errors())
        text += wxString::Format("[link] %s:%d:%d%s\n", wxFileName(e.file).GetFullName(), e.line, e.col,
                                 e.warning ? " (warning)" : "");
    wxPrintf("----- OUTPUT (%s) -----\n%s----- END (%s) -----\n", m_selfBuild, text, ok ? "OK" : "GAGAL");
    fflush(stdout);
    m_selfBuild.clear();
    extern void SetAppExitCode(int);
    SetAppExitCode(ok ? 0 : 1);
    CallAfter([this] { Close(true); });
}

void MainFrame::StartEditorSelfTest() {
    if (m_selfTestLimit == 0) m_selfTestLimit = 100000;  // OnClose tanpa dialog konfirmasi
    CallAfter([this] {
        struct Case {
            const char *text, *what, *with;
            int flags;
            const char* expect;
            int count;
        };
        static const Case kCases[] = {
            {"aaaa", "a", "", 0, "", 4},
            {"a;;;;b", ";", "", 0, "ab", 4},
            {"aaaa", "a", "b", 0, "bbbb", 4},
            {"abab", "ab", "abab", 0, "abababab", 2},  // pengganti memuat teks yang dicari
            {"Foo foo FOO", "foo", "x", wxSTC_FIND_MATCHCASE, "Foo x FOO", 1},
            {"cat concat cat", "cat", "dog", wxSTC_FIND_WHOLEWORD, "dog concat dog", 2},
            {"é;é;", ";", "", 0, "éé", 2},
            {"", "a", "", 0, "", 0},
            {"abc", "", "x", 0, "abc", 0},  // teks cari kosong ditolak
        };
        // Frame tersembunyi tersendiri: event editor tidak sampai ke tab yang sedang terbuka.
        auto* host = new wxFrame(nullptr, wxID_ANY, "editor-selftest");
        auto* ed = new EditorView(host);
        int fails = 0;
        for (const Case& c : kCases) {
            ed->SetText(wxString::FromUTF8(c.text));
            const int n = ed->ReplaceAll(wxString::FromUTF8(c.what), wxString::FromUTF8(c.with), c.flags);
            const wxString got = ed->GetText();
            const bool ok = got == wxString::FromUTF8(c.expect) && n == c.count;
            fails += ok ? 0 : 1;
            wxPrintf("[editor] %s Replace All \"%s\": '%s' → '%s' = \"%s\" (%d×)\n", ok ? "ok   " : "GAGAL",
                     wxString::FromUTF8(c.text), wxString::FromUTF8(c.what), wxString::FromUTF8(c.with), got, n);
        }
        ed->SetText("a;;;;b");
        ed->EmptyUndoBuffer();
        ed->ReplaceAll(";", "", 0);
        ed->Undo();  // satu langkah undo mengembalikan semuanya
        const bool undoOk = ed->GetText() == "a;;;;b";
        fails += undoOk ? 0 : 1;
        wxPrintf("[editor] %s satu Undo mengembalikan Replace All\n", undoOk ? "ok   " : "GAGAL");
        fails += RunComponentSelfTest(host);
        host->Destroy();
        wxPrintf("[editor] selesai: %d gagal\n", fails);
        fflush(stdout);
        extern void SetAppExitCode(int);
        SetAppExitCode(fails ? 1 : 0);
        CallAfter([this] { Close(true); });
    });
}

void MainFrame::StartAiSelfTest(const wxString& prompt) {
    if (m_selfTestLimit == 0) m_selfTestLimit = 100000;
    if (!m_ai) OpenAi();
    CallAfter([this, prompt] {
        const auto finish = [this](const wxString& text, bool ok) {
            if (!m_shotPath.empty()) {
                Update();
                platform::SnapshotWindow(this, m_shotPath);
                m_shotPath.clear();
            }
            wxPrintf("----- AI -----\n%s\n----- END AI -----\n", text);
            fflush(stdout);
            extern void SetAppExitCode(int);
            SetAppExitCode(ok ? 0 : 1);
            CallAfter([this] { Close(true); });
        };
        if (ChatBox* chat = m_ai->Chat()) {
            chat->onTurnDone = [chat, finish] { finish(chat->ChatText(), !chat->ChatText().Contains("⚠")); };
            chat->SendForTest(prompt);
        } else {
            const bool ok = TypeIntoTerminal(m_ai->Terminal(), prompt);
            finish(m_ai->Terminal()->Text(), ok);
        }
    });
}
