add_executable(LumeLite WIN32 lite/lite.cpp lite/brand.rc apps/shell/glass_settings_session.cpp)
target_compile_definitions(LumeLite PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_options(LumeLite PRIVATE /utf-8 /bigobj)
target_include_directories(LumeLite PRIVATE . "${LUME_WEBVIEW2_PACKAGE}/build/native/include")
target_link_libraries(LumeLite PRIVATE lume-dock-session lume-dynamic-island lume-calendar-session
  lume-taskbar-session lume-minimize-animation-session lume-organizer-session lume-desktop-icons-session
  lume-native-clock lume-widget-material lume-widget-ui lume-platform-windows lume-core
  "${LUME_WEBVIEW2_PACKAGE}/build/native/x64/WebView2LoaderStatic.lib" comctl32 ole32 shell32 shlwapi version gdiplus user32 dwmapi oleaut32 uuid)
add_dependencies(LumeLite LumeIconHost lume-taskbar-assets lume-material-dll LumeMinimizeHost)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/lite/settings.html" LITE_PAGE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS lite/settings.html)
string(REPLACE "\n" "\n)LitePage\"\nLR\"LitePage(" LITE_PAGE "${LITE_PAGE}")
configure_file(lite/page.h.in lite-page.h @ONLY)
target_include_directories(LumeLite PRIVATE "${CMAKE_BINARY_DIR}")
