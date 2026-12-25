cmake_minimum_required(VERSION 3.20)
# macOS 11+ (harus diset sebelum project()); berlaku juga untuk wxWidgets.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS")
project(turboIDE VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(APPLE)
  enable_language(OBJCXX)
endif()
if(MSVC)
  # Runtime statis (/MT) untuk turboIDE DAN wxWidgets: satu .exe tanpa DLL VC++.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# wxWidgets (default): diunduh & dibangun statis dengan modul tak terpakai
# dimatikan + patch cat-native wxSTC (cmake/PatchWx.cmake). Ini versi ringan:
# satu binary tanpa dependency, RAM jauh lebih kecil di macOS/GTK3.
# -DTURBO_FETCH_WX=OFF memakai wxWidgets sistem (build pertama lebih cepat,
# tapi tanpa patch → RAM lebih besar).
# ---------------------------------------------------------------------------
option(TURBO_FETCH_WX "Download and statically build (patched) wxWidgets" ON)
set(TURBO_WX_VERSION "3.4.0" CACHE STRING "wxWidgets version for TURBO_FETCH_WX")

if(TURBO_FETCH_WX)
  include(FetchContent)
  set(wxBUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(wxBUILD_SAMPLES OFF CACHE STRING "" FORCE)
  set(wxBUILD_TESTS OFF CACHE STRING "" FORCE)
  set(wxBUILD_DEMOS OFF CACHE BOOL "" FORCE)
  set(wxBUILD_INSTALL OFF CACHE BOOL "" FORCE)  # header & lib wx jangan ikut masuk paket Linux
  set(wxBUILD_PRECOMP OFF CACHE STRING "" FORCE)
  if(MSVC)
    set(wxBUILD_USE_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
  endif()
  foreach(opt WEBVIEW MEDIACTRL RICHTEXT PROPGRID RIBBON HTML WXHTML_HELP XRC OPENGL GLCANVAS
              XML LIBTIFF LIBWEBP LIBJPEG ACTIVEX)
    set(wxUSE_${opt} OFF CACHE STRING "" FORCE)
  endforeach()
  set(wxUSE_STC ON CACHE STRING "" FORCE)
  set(wxUSE_AUI ON CACHE STRING "" FORCE)
  set(wxUSE_WEBREQUEST ON CACHE STRING "" FORCE)
  set(wxUSE_SECRETSTORE ON CACHE STRING "" FORCE)
  FetchContent_Declare(wxWidgets
    URL https://github.com/wxWidgets/wxWidgets/releases/download/v${TURBO_WX_VERSION}/wxWidgets-${TURBO_WX_VERSION}.tar.bz2
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PATCH_COMMAND ${CMAKE_COMMAND} -DWX_SOURCE_DIR=<SOURCE_DIR> -P ${CMAKE_SOURCE_DIR}/cmake/PatchWx.cmake)
  FetchContent_MakeAvailable(wxWidgets)
  set(TURBO_WX_LIBS wx::stc wx::aui wx::net wx::core wx::base)
else()
  find_package(wxWidgets 3.2 REQUIRED COMPONENTS stc aui net core base)
  include(${wxWidgets_USE_FILE})
  set(TURBO_WX_LIBS ${wxWidgets_LIBRARIES})
endif()

# ---------------------------------------------------------------------------
set(TURBO_SOURCES
  src/app/App.cpp
  src/app/MainFrame.cpp
  src/app/MainFrameBuild.cpp
  src/app/MainFrameGit.cpp
  src/app/SelfTest.cpp
  src/editor/EditorView.cpp
  src/editor/Indent.cpp
  src/editor/ShellIndent.cpp
  src/editor/FileIO.cpp
  src/lang/Languages.cpp
  src/lang/Keywords.cpp
  src/lang/LineStyler.cpp
  src/theme/Theme.cpp
  src/build/Toolchains.cpp
  src/build/ErrorParser.cpp
  src/build/Runner.cpp
  src/build/SshTunnel.cpp
  src/build/BuildPlan.cpp
  src/ui/Icons.cpp
  src/ui/TabBar.cpp
  src/ui/FlatToolBar.cpp
  src/ui/StatusBar.cpp
  src/ui/ProjectTree.cpp
  src/ui/OutputPanel.cpp
  src/ui/Dialogs.cpp
  src/ai/SseParser.cpp
  src/ai/ApiBackend.cpp
  src/ai/AgentRef.cpp
  src/ai/AuthStatus.cpp
  src/git/Git.cpp
  src/git/GitDialogs.cpp
  src/git/GitHistory.cpp
  src/ai/ChatView.cpp
  src/ai/ChatBox.cpp
  src/ai/AiPanel.cpp
  src/ai/LoginDialog.cpp
  src/term/CharWidth.cpp
  src/term/VtScreen.cpp
  src/term/TermInput.cpp
  src/term/TermText.cpp
  src/term/Shell.cpp
  src/term/TermView.cpp
  src/util/Paths.cpp
  src/util/Config.cpp
  src/util/Secrets.cpp
  src/util/MemoryStat.cpp
  src/util/ShellEnv.cpp
  src/util/Json.cpp
  src/util/Platform.cpp
  third_party/yyjson/yyjson.c
)
if(APPLE)
  list(APPEND TURBO_SOURCES src/util/Platform_mac.mm resources/macos/turboIDE.icns)
  set_source_files_properties(resources/macos/turboIDE.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()
if(WIN32)
  list(APPEND TURBO_SOURCES src/term/Pty_win.cpp resources/windows/turboide.rc resources/windows/turboide.manifest)
  set_source_files_properties(resources/windows/turboide.rc PROPERTIES
    OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/resources/windows/turboide.ico)
else()
  list(APPEND TURBO_SOURCES src/term/Pty_unix.cpp)
endif()

add_executable(turboIDE WIN32 MACOSX_BUNDLE ${TURBO_SOURCES})
target_include_directories(turboIDE PRIVATE src third_party)
target_link_libraries(turboIDE PRIVATE ${TURBO_WX_LIBS})
target_compile_definitions(turboIDE PRIVATE TURBO_VERSION="${PROJECT_VERSION}")

if(MSVC)
  target_compile_options(turboIDE PRIVATE /W3 /utf-8 /permissive-)
  target_compile_definitions(turboIDE PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  target_compile_options(turboIDE PRIVATE -Wall -Wno-unused-parameter)
endif()
if(WIN32)
  target_link_libraries(turboIDE PRIVATE psapi shell32)
elseif(NOT APPLE)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0)  # sudah dibutuhkan GTK; di sini untuk headernya
  target_link_libraries(turboIDE PRIVATE PkgConfig::GLIB)
endif()
if(APPLE)
  target_link_libraries(turboIDE PRIVATE "-framework Cocoa")
  set_target_properties(turboIDE PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/resources/macos/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "turboIDE"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.turboide.app"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
endif()

# Binary ramping untuk rilis: LTO + strip.
include(CheckIPOSupported)
check_ipo_supported(RESULT turbo_ipo OUTPUT turbo_ipo_msg LANGUAGES C CXX)
if(turbo_ipo AND CMAKE_BUILD_TYPE STREQUAL "Release")
  set_property(TARGET turboIDE PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()
if(NOT MSVC AND CMAKE_BUILD_TYPE STREQUAL "Release")
  if(APPLE)
    target_link_options(turboIDE PRIVATE -Wl,-dead_strip)
    add_custom_command(TARGET turboIDE POST_BUILD
      COMMAND strip -x $<TARGET_FILE:turboIDE> VERBATIM)
  else()
    target_link_options(turboIDE PRIVATE -s -Wl,--gc-sections)
  endif()
endif()

# Versi untuk skrip packaging (CI).
file(WRITE "${CMAKE_BINARY_DIR}/VERSION" "${PROJECT_VERSION}")

if(UNIX AND NOT APPLE)
  install(TARGETS turboIDE RUNTIME DESTINATION bin)
  install(FILES resources/linux/turboide.desktop DESTINATION share/applications)
  install(DIRECTORY resources/linux/icons DESTINATION share)
  install(FILES resources/THIRD_PARTY_NOTICES.txt DESTINATION share/doc/turboide)
  # Paket Linux: cd build && cpack → .deb + .tar.gz
  # (paket pacman & AppImage dibuat dari .tar.gz: .github/scripts/)
  set(CPACK_GENERATOR "DEB;TGZ")
  set(CPACK_PACKAGE_NAME "turboide")
  set(CPACK_PACKAGE_VENDOR "turboIDE")
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "IDE native yang ringan: tulis, compile, jalan")
  set(CPACK_PACKAGE_FILE_NAME "turboIDE-${PROJECT_VERSION}-linux-x86_64")
  set(CPACK_DEBIAN_FILE_NAME "turboIDE-${PROJECT_VERSION}-linux-amd64.deb")
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "turboIDE")
  set(CPACK_DEBIAN_PACKAGE_SECTION "devel")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "libsecret-1-0")  # dibuka saat jalan, tidak terlihat shlibdeps
  set(CPACK_STRIP_FILES ON)
  include(CPack)
endif()

# ---------------------------------------------------------------------------
# Installer Windows (Inno Setup 6.3+): cmake --build build --target installer
# → build/dist/turboIDE-<versi>-windows-x64-setup.exe. Skrip .iss dibuat di
# semua OS (mudah diperiksa), target-nya hanya ada di Windows bila ISCC ada.
# ---------------------------------------------------------------------------
file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/dist" TURBO_DIST_DIR)
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/resources/THIRD_PARTY_NOTICES.txt" TURBO_NOTICES)
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/resources/windows/turboide.ico" TURBO_ICON)
set(TURBO_ISS_ASSOC "")
foreach(ext java py pyw php html htm js mjs cjs rs dart sql yaml yml json jsonc md sh log txt)
  string(APPEND TURBO_ISS_ASSOC
    "Root: HKA; Subkey: \"Software\\Classes\\Applications\\{#AppExe}\\SupportedTypes\"; ValueType: string; ValueName: \".${ext}\"; ValueData: \"\"; Tasks: openwith\n"
    "Root: HKA; Subkey: \"Software\\Classes\\.${ext}\\OpenWithList\\{#AppExe}\"; Flags: uninsdeletekey; Tasks: openwith\n")
endforeach()
file(READ "${CMAKE_SOURCE_DIR}/resources/windows/turboide.iss.in" turbo_iss)
string(CONFIGURE "${turbo_iss}" turbo_iss @ONLY)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/turboide.iss" CONTENT "${turbo_iss}")
if(WIN32)
  set(turbo_pf86 "ProgramFiles(x86)")
  find_program(TURBO_ISCC NAMES iscc ISCC
    PATHS "$ENV{${turbo_pf86}}/Inno Setup 6" "$ENV{ProgramFiles}/Inno Setup 6" "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6")
  if(TURBO_ISCC)
    add_custom_target(installer
      COMMAND "${TURBO_ISCC}" /Q "${CMAKE_BINARY_DIR}/turboide.iss"
      DEPENDS turboIDE
      COMMENT "Membuat installer Windows (Inno Setup)")
  else()
    message(STATUS "Inno Setup (ISCC) tidak ditemukan: target 'installer' tidak tersedia")
  endif()
endif()

# Uji unit logika non-GUI: cmake -DTURBO_TESTS=ON … && ctest
option(TURBO_TESTS "Build unit tests" OFF)
if(TURBO_TESTS)
  enable_testing()
  add_executable(turbo_tests
    tests/UnitTests.cpp
    src/build/BuildPlan.cpp src/build/ErrorParser.cpp src/build/Toolchains.cpp src/build/SshTunnel.cpp
    src/lang/Languages.cpp src/lang/Keywords.cpp src/lang/LineStyler.cpp
    src/editor/Indent.cpp src/editor/ShellIndent.cpp src/editor/EditorView.cpp src/editor/FileIO.cpp
    src/theme/Theme.cpp src/ai/SseParser.cpp src/ai/AuthStatus.cpp src/ai/AgentRef.cpp src/git/Git.cpp
    src/term/CharWidth.cpp src/term/VtScreen.cpp src/term/TermInput.cpp src/term/TermText.cpp
    src/util/Paths.cpp src/util/Config.cpp src/util/Secrets.cpp src/util/ShellEnv.cpp src/util/Json.cpp
    third_party/yyjson/yyjson.c)
  target_include_directories(turbo_tests PRIVATE src third_party)
  target_link_libraries(turbo_tests PRIVATE ${TURBO_WX_LIBS})
  if(MSVC)
    target_compile_options(turbo_tests PRIVATE /utf-8)
  endif()
  add_test(NAME unit COMMAND turbo_tests)
endif()
