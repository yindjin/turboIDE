# Patch kecil untuk wxWidgets yang dibangun sendiri (TURBO_FETCH_WX=ON).
#
# wxStyledTextCtrl::OnPaint memakai wxBufferedPaintDC (bitmap seukuran jendela).
# Di macOS & GTK3 toolkit-nya sudah double-buffer secara native, jadi buffer itu
# mubazir: di macOS Retina satu editor bisa memakan +50 MB (CGImage/IOSurface)
# dan +100 MB lagi saat kursor berkedip. Ganti dengan wxPaintDC di platform itu.
set(file "${WX_SOURCE_DIR}/src/stc/stc.cpp")
file(READ "${file}" text)
string(FIND "${text}" "turboIDE-native-paint" already)
if(already EQUAL -1)
  string(REPLACE
    "    wxBufferedPaintDC dc(this, m_buffer);"
    "#if defined(__WXOSX__) || defined(__WXGTK3__) // turboIDE-native-paint\n    wxPaintDC dc(this);\n#else\n    wxBufferedPaintDC dc(this, m_buffer);\n#endif"
    patched "${text}")
  if(patched STREQUAL text)
    message(FATAL_ERROR "PatchWx: baris OnPaint tidak ditemukan di ${file}")
  endif()
  file(WRITE "${file}" "${patched}")
  message(STATUS "PatchWx: wxSTC memakai cat native di macOS/GTK3")
endif()
