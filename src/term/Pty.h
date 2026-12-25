#pragma once
#include <wx/arrstr.h>
#include <wx/string.h>
#include <wx/utils.h>

#include <functional>
#include <memory>
#include <string>

struct PtyCommand {
    wxArrayString argv;  // argv[0] = path lengkap program
    bool login = false;  // shell login: nama programnya diawali "-", seperti di Terminal macOS
    wxString cwd;
    wxEnvVariableHashMap env;
    std::string typed;  // diketikkan ke shell begitu ia siap menerima perintah
};

// Terminal semu: PTY di macOS/Linux, ConPTY di Windows 10 1809+. Program di dalamnya berjalan persis seperti di
// aplikasi terminal. Semua fungsi dan callback berjalan di thread UI.
class Pty {
public:
    Pty();
    ~Pty();  // menutup terminal: programnya menerima hangup, seperti saat jendela terminal ditutup

    bool Start(const PtyCommand& c, int cols, int rows, wxString* err);
    void Write(const std::string& data);
    void Resize(int cols, int rows);
    bool Running() const;
    bool Busy() const;  // ada program lain yang berjalan di dalam shell

    enum class Input { Program, Line, Editor };
    Input Reading() const;  // siapa yang membaca ketikan: program, mode baris biasa (sh), atau editor baris shell

    std::function<void(const char* data, size_t n)> onData;
    std::function<void()> onExit;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
