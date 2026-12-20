#pragma once
#include "lang/Languages.h"

#include <wx/string.h>

enum class JavaTool { Auto = 0, Javac, Ant, Gradle, Maven };
const char* JavaToolName(JavaTool t);

struct SqlConn {
    wxString host, port, user, database;
    bool Configured() const { return !user.empty(); }
};

// Pengaturan per folder proyek (disimpan di INI, password di keychain).
struct ProjectSettings {
    wxString dir;  // kosong = tanpa proyek
    JavaTool javaTool = JavaTool::Auto;
    LangId sqlDefault = LangId::MySQL;
    SqlConn mysql{"127.0.0.1", "3306", "", ""};
    SqlConn pg{"127.0.0.1", "5432", "", ""};
    int phpPort = 8000;
    wxString flutterDevice;  // kosong = desktop OS ini (macos / windows / linux)

    static ProjectSettings Load(const wxString& dir);
    void Save() const;
    wxString Group() const;
    wxString SecretService(LangId dialect) const;
    const SqlConn& Conn(LangId dialect) const { return dialect == LangId::PostgreSQL ? pg : mysql; }
    SqlConn& Conn(LangId dialect) { return dialect == LangId::PostgreSQL ? pg : mysql; }
};
