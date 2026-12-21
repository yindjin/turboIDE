#pragma once
#include <wx/bmpbndl.h>
#include <wx/colour.h>

// Ikon SVG mini yang diwarnai sesuai tema (tanpa file gambar terpisah).
enum class Icon { New, Open, Save, Compile, Run, Stop, Theme, Ai, Folder, File, Close, Git };

wxBitmapBundle MakeIcon(Icon icon, const wxColour& colour, int sizeDip = 16);
