#pragma once
#include "ai/AiTypes.h"

class wxWindow;

enum class LoginResult { None, Changed, SignIn };  // SignIn = jalankan login resmi CLI-nya di terminal AI box

// Dua jalur: akun langganan lewat CLI resmi vendor, atau API key.
LoginResult ShowLoginDialog(wxWindow* parent, AiProvider p);
