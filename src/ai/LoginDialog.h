#pragma once
#include "ai/AiTypes.h"

class wxWindow;

// Dua jalur login: API key (in-process) atau akun langganan lewat CLI resmi
// vendor. true = status login berubah.
bool ShowLoginDialog(wxWindow* parent, AiProvider p);
