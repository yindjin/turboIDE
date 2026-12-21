#include "ui/Icons.h"

#include <string>

namespace {

const char* Svg(Icon i) {
    switch (i) {
        case Icon::New:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M6 3h8l4 4v14H6z" fill="none" stroke="#C" stroke-width="1.8" stroke-linejoin="round"/><path d="M14 3v4h4M12 11v6M9 14h6" fill="none" stroke="#C" stroke-width="1.8" stroke-linecap="round"/></svg>)svg";
        case Icon::Open:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M3 6h6l2 2h10v11H3z" fill="none" stroke="#C" stroke-width="1.8" stroke-linejoin="round"/></svg>)svg";
        case Icon::Save:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M4 4h13l3 3v13H4z" fill="none" stroke="#C" stroke-width="1.8" stroke-linejoin="round"/><path d="M8 4v5h7V4M8 20v-6h8v6" fill="none" stroke="#C" stroke-width="1.8" stroke-linejoin="round"/></svg>)svg";
        case Icon::Compile:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M14 4l6 6-3 3-6-6z" fill="#C"/><path d="M12.5 8.5L4 17l3 3 8.5-8.5" fill="none" stroke="#C" stroke-width="2" stroke-linecap="round"/></svg>)svg";
        case Icon::Run:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M7 4l13 8-13 8z" fill="#C"/></svg>)svg";
        case Icon::Stop:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><rect x="6" y="6" width="12" height="12" rx="2" fill="#C"/></svg>)svg";
        case Icon::Theme:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><circle cx="12" cy="12" r="8" fill="none" stroke="#C" stroke-width="1.8"/><path d="M12 4a8 8 0 0 1 0 16z" fill="#C"/></svg>)svg";
        case Icon::Ai:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M12 3l2.2 6.8L21 12l-6.8 2.2L12 21l-2.2-6.8L3 12l6.8-2.2z" fill="#C"/></svg>)svg";
        case Icon::Folder:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M3 6h7l2 2h9v11H3z" fill="#C"/></svg>)svg";
        case Icon::File:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M6 3h8l4 4v14H6z" fill="none" stroke="#C" stroke-width="1.8" stroke-linejoin="round"/></svg>)svg";
        case Icon::Git:  // dua cabang: commit utama + branch yang bergabung
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><circle cx="7" cy="5.5" r="2.2" fill="none" stroke="#C" stroke-width="1.8"/><circle cx="7" cy="18.5" r="2.2" fill="none" stroke="#C" stroke-width="1.8"/><circle cx="17" cy="8" r="2.2" fill="none" stroke="#C" stroke-width="1.8"/><path d="M7 7.7v8.6M17 10.2c0 3.5-4 4.3-9.2 6.8" fill="none" stroke="#C" stroke-width="1.8" stroke-linecap="round"/></svg>)svg";
        case Icon::Close:
            return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M6 6l12 12M18 6L6 18" fill="none" stroke="#C" stroke-width="2.2" stroke-linecap="round"/></svg>)svg";
    }
    return "";
}

}  // namespace

wxBitmapBundle MakeIcon(Icon icon, const wxColour& colour, int sizeDip) {
    std::string svg = Svg(icon);
    const std::string hex = colour.GetAsString(wxC2S_HTML_SYNTAX).utf8_string();  // "#rrggbb"
    for (size_t p = svg.find("\"#C\""); p != std::string::npos; p = svg.find("\"#C\"", p))
        svg.replace(p + 1, 2, hex);
    return wxBitmapBundle::FromSVG(svg.c_str(), wxSize(sizeDip, sizeDip));
}
