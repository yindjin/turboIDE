#pragma once
#include "build/ProjectSettings.h"
#include "build/Runner.h"

#include <string>
#include <vector>

struct Document;

enum class BuildAction { Compile, Run, CompileRun, Serve, RunSelection };

struct BuildRequest {
    BuildAction action = BuildAction::Run;
    const Document* doc = nullptr;
    wxString projectDir;
    const ProjectSettings* ps = nullptr;
    std::string text;       // isi dokumen atau seleksi (dipakai SQL/JSON)
    int textStartLine = 0;  // 0-based: baris awal seleksi
};

struct BuildPlan {
    std::vector<BuildStep> steps;
    wxString error;   // tidak bisa dijalankan: tampilkan ke user
    wxString info;    // pesan biasa (mis. HTML tidak perlu compile)
    wxString openUrl; // cukup buka di browser
    bool needSqlConnection = false;
    bool checkJson = false;
    bool checkYaml = false;
    wxString label;   // "Java · Maven"
};

BuildPlan MakeBuildPlan(const BuildRequest& r);
