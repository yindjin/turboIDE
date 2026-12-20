#pragma once
#include "build/ProjectSettings.h"

class wxWindow;

struct SettingsResult {
    bool accepted = false;
    bool fontChanged = false;
    bool themeChanged = false;
    bool dark = true;
};

SettingsResult ShowSettingsDialog(wxWindow* parent);
bool ShowSqlDialog(wxWindow* parent, ProjectSettings* ps, LangId focus);
