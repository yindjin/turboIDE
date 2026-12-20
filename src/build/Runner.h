#pragma once
#include "build/ErrorParser.h"

#include <wx/arrstr.h>
#include <wx/event.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

class wxProcess;

enum OutStyle { kOutText = 0, kOutStderr, kOutCmd, kOutInfo, kOutOk, kOutFail, kOutLinkErr, kOutLinkWarn, kOutInput };

// Tujuan output (diimplementasikan OutputPanel).
class OutputSink {
public:
    virtual ~OutputSink() = default;
    virtual void Append(const std::string& utf8, int style) = 0;
    virtual void AppendLine(const std::string& utf8, int style, const ErrorLoc* loc = nullptr) = 0;
    virtual void SetRunning(bool running) = 0;
};

struct BuildStep {
    wxString title;  // "Compile", "Run", …
    wxArrayString argv;
    wxString cwd;
    std::map<wxString, wxString> env;
    std::string stdinData;  // diumpankan lalu stdin ditutup (SQL)
    ErrorContext errCtx;
    std::vector<wxString> tempFiles;  // dihapus setelah langkah selesai
    wxString failHint;
    wxString openUrlAfterStart;  // php -S → buka browser setelah server hidup
};

// Menjalankan langkah-langkah build berurutan sebagai proses terpisah,
// output di-stream baris per baris; Stop membunuh seluruh pohon proses.
class Runner : public wxEvtHandler {
public:
    explicit Runner(OutputSink* out);
    ~Runner() override;

    bool Running() const { return m_proc != nullptr; }
    void Run(std::vector<BuildStep> steps, std::function<void(bool ok)> done = {});
    void Stop();
    void SendInput(const wxString& text);
    void SendEof();

    void OnProcessEnd(int status);  // dipanggil oleh proses anak

private:
    void StartStep();
    void Finish(bool ok);
    void Pump();
    void Feed(int stream, const char* data, size_t n);
    void EmitLine(int stream, std::string line);
    void EmitPartial(int stream);
    void OnTimer(wxTimerEvent&);

    OutputSink* m_out;
    std::vector<BuildStep> m_steps;
    size_t m_idx = 0;
    std::function<void(bool)> m_done;
    wxProcess* m_proc = nullptr;
    long m_pid = 0;
    wxTimer m_timer, m_killTimer, m_urlTimer;
    wxStopWatch m_watch;
    std::string m_pend[2];
    bool m_partialOpen[2] = {false, false};
    long long m_lastData[2] = {0, 0};
    std::string m_stdin;
    size_t m_stdinPos = 0;
    bool m_stopping = false;
};

wxString DisplayCommand(const BuildStep& s);
std::string StripAnsi(const std::string& s);
