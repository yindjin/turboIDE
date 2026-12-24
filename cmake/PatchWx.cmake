# Patch kecil untuk wxWidgets yang dibangun sendiri (TURBO_FETCH_WX=ON).
# Aman dijalankan ulang; build gagal bila teks aslinya tidak ada lagi (mis. versi wx berubah).
function(turbo_patch path from to note)
  set(file "${WX_SOURCE_DIR}/${path}")
  file(READ "${file}" text)
  string(FIND "${text}" "${to}" already)
  if(NOT already EQUAL -1)
    return()
  endif()
  string(REPLACE "${from}" "${to}" patched "${text}")
  if(patched STREQUAL text)
    message(FATAL_ERROR "PatchWx: teks yang harus diganti tidak ditemukan di ${file}")
  endif()
  file(WRITE "${file}" "${patched}")
  message(STATUS "PatchWx: ${note}")
endfunction()

# wxStyledTextCtrl::OnPaint memakai wxBufferedPaintDC (bitmap seukuran jendela).
# Di macOS & GTK3 toolkit-nya sudah double-buffer secara native, jadi buffer itu
# mubazir: di macOS Retina satu editor bisa memakan +50 MB (CGImage/IOSurface)
# dan +100 MB lagi saat kursor berkedip. Ganti dengan wxPaintDC di platform itu.
turbo_patch(src/stc/stc.cpp
  "    wxBufferedPaintDC dc(this, m_buffer);"
  "#if defined(__WXOSX__) || defined(__WXGTK3__) // turboIDE-native-paint\n    wxPaintDC dc(this);\n#else\n    wxBufferedPaintDC dc(this, m_buffer);\n#endif"
  "wxSTC memakai cat native di macOS/GTK3")

# wx membuka "libsecret-1.so", padahal di Debian/Ubuntu nama itu hanya ada di paket -dev:
# password database & API key jadi tidak bisa disimpan. Pakai nama runtime-nya, yang ada
# di semua distro.
turbo_patch(src/unix/secretstore.cpp
  "gs_dynlib.Load(\"libsecret-1\")"
  "gs_dynlib.Load(\"libsecret-1.so.0\")"
  "Secret Service dibuka lewat libsecret-1.so.0")

# Bila semua teks muat, Scintilla memberi lebar gulir yang lebih kecil dari halamannya. GTK3
# menganggapnya gulir kelewatan dan terus menggambar bayangan di tepi kanan editor.
turbo_patch(src/stc/ScintillaWX.cpp
  "        pageWidth = horizEnd + 1;\n"
  "        pageWidth = horizEnd + 1;\n#ifdef __WXGTK3__ // turboIDE\n    if (horizEnd < pageWidth)\n        horizEnd = pageWidth;\n#endif\n"
  "tanpa bayangan gulir di tepi editor (GTK3)")
