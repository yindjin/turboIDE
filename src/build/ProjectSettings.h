#pragma once
#include "lang/Languages.h"

#include <wx/string.h>

enum class JavaTool { Auto = 0, Javac, Ant, Gradle, Maven };
const char* JavaToolName(JavaTool t);

// SSL/TLS ke server database. Verifikasi "CA + nama host" = VERIFY_IDENTITY (MySQL) /
// verify-full (PostgreSQL).
enum class SslMode { Off = 0, Required, VerifyCa, VerifyIdentity };

struct SqlConn {
    wxString host, port, user, database;  // dengan SSH tunnel: alamat database dilihat dari server SSH
    SslMode ssl = SslMode::Off;
    wxString sslCa, sslCert, sslKey;  // path file; isinya tidak pernah disalin
    bool ssh = false;
    wxString sshHost, sshPort = "22", sshUser, sshKey;  // key opsional (tanpa key: agent / password)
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
