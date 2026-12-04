cmake_minimum_required(VERSION 3.20)
if(CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Minimum macOS version")
endif()
project(X32Rack VERSION 0.1.0 LANGUAGES CXX)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

add_library(x32_core STATIC
  src/signal/mixer.cpp
  src/signal/signal_path.cpp
  src/signal/ports.cpp
  src/signal/rta.cpp
  src/processing/channel_processing.cpp
  src/processing/equalizer.cpp
  src/effects/effect_dsp.cpp
  src/effects/effect_parameters.cpp
  src/effects/effects_delay.cpp
)
target_include_directories(x32_core PUBLIC src)
target_compile_definitions(x32_core PUBLIC X32_VERSION="${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
add_library(x32_media STATIC src/media/wav.cpp)
target_link_libraries(x32_media PUBLIC x32_core)

if(WIN32 OR APPLE)
  include(FetchContent)
  if(WIN32)
    set(RTAUDIO_API_ASIO ON CACHE BOOL "ASIO")
    set(RTAUDIO_API_WASAPI ON CACHE BOOL "WASAPI")
  endif()
  set(RTAUDIO_BUILD_SHARED_LIBS OFF CACHE BOOL "Static RtAudio")
  set(RTAUDIO_BUILD_TESTING OFF CACHE BOOL "RtAudio tests")
  FetchContent_Declare(rtaudio
    URL https://codeload.github.com/thestk/rtaudio/tar.gz/b4f04903312e0e0efffbe77655172e0f060dc085
    URL_HASH SHA256=8f6119875e28e3a7a6c5bc8ba8aa2d2644a8d6166bd1ff7ee07ca6f0d29b88cf
  )
  set(CMAKE_EXPORT_NO_PACKAGE_REGISTRY ON)
  FetchContent_MakeAvailable(rtaudio)
  if(WIN32)
    add_library(X32UsbAsio SHARED src/audio/xusb_asio.cpp src/audio/xusb_asio.def)
    target_include_directories(X32UsbAsio PRIVATE src "${rtaudio_SOURCE_DIR}/include")
    target_link_libraries(X32UsbAsio PRIVATE ole32 uuid winmm)
    add_executable(X32UsbSetup WIN32 src/audio/xusb_setup.cpp)
    target_link_libraries(X32UsbSetup PRIVATE shell32 advapi32)
    enable_language(RC)
  endif()
  target_sources(x32_media PRIVATE src/media/usb_recorder.cpp)
  add_library(x32_console STATIC
    src/console/library.cpp
    src/console/scenes.cpp
    src/console/scene_exchange.cpp
    src/app/settings.cpp
    src/app/show_store.cpp
  )
  target_link_libraries(x32_console PUBLIC x32_core)

  add_library(x32_panel STATIC
    src/ui/drawing.cpp
    src/ui/rack.cpp
    src/ui/rack_art.cpp
    src/lcd/display.cpp
    src/lcd/lcd.cpp
    src/lcd/home.cpp
    src/lcd/home_screen.cpp
    src/lcd/processing_page.cpp
    src/lcd/effects_screen.cpp
    src/lcd/library_screen.cpp
    src/lcd/meters_screen.cpp
    src/lcd/monitor_screen.cpp
    src/lcd/routing_screen.cpp
    src/lcd/scenes_screen.cpp
    src/lcd/setup_screen.cpp
    src/lcd/usb_screen.cpp
  )
  target_link_libraries(x32_panel PUBLIC x32_console)

  add_library(x32_remote STATIC src/remote/osc.cpp)
  target_link_libraries(x32_remote PUBLIC x32_panel)

  add_library(x32_input_files STATIC src/ui/input_files.cpp)
  target_link_libraries(x32_input_files PUBLIC x32_media)

  if(WIN32)
    target_link_libraries(x32_panel PUBLIC gdiplus PRIVATE shlwapi)
    target_link_libraries(x32_remote PUBLIC ws2_32)

    add_executable(X32Rack WIN32
      src/app.cpp
      src/audio/monitor.cpp
      src/audio/xusb_card.cpp
      src/audio/physical_audio.cpp
      src/audio/channel_names.cpp
      src/ui/connections_dialog.cpp
      src/ui/tooltips.cpp
      src/resources/panel.rc
    )
    if(MSVC)
      target_link_options(X32Rack PRIVATE "/MANIFESTDEPENDENCY:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'")
    endif()
    target_link_libraries(X32Rack PRIVATE x32_panel x32_remote x32_media x32_input_files rtaudio comdlg32 comctl32 ole32 shell32 winmm)
    add_dependencies(X32Rack X32UsbAsio X32UsbSetup)
    install(TARGETS X32Rack X32UsbAsio X32UsbSetup RUNTIME DESTINATION . LIBRARY DESTINATION .)
    foreach(target IN ITEMS x32_media x32_console x32_panel x32_remote x32_input_files X32Rack X32UsbAsio X32UsbSetup)
      target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    endforeach()
  else()
    include(cmake/macos.cmake)
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(effects_test tests/effects.cpp)
  target_link_libraries(effects_test PRIVATE x32_core)
  add_test(NAME effects_dsp COMMAND effects_test)
  add_executable(signal_test tests/signal.cpp)
  target_link_libraries(signal_test PRIVATE x32_media)
  add_test(NAME signal_path COMMAND signal_test)
  if(WIN32 OR APPLE)
    add_executable(show_store_test tests/show_store.cpp)
    target_link_libraries(show_store_test PRIVATE x32_console)
    add_test(NAME show_folder COMMAND show_store_test)
    add_executable(scene_exchange_test tests/scene_exchange.cpp)
    target_link_libraries(scene_exchange_test PRIVATE x32_console)
    add_test(NAME native_scene_parameters COMMAND scene_exchange_test)
  endif()
  if(WIN32)
    add_executable(xusb_test tests/xusb.cpp src/audio/xusb_card.cpp)
    target_compile_definitions(xusb_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(xusb_test PRIVATE "${rtaudio_SOURCE_DIR}/include")
    target_link_libraries(xusb_test PRIVATE x32_core ole32 uuid)
    add_dependencies(xusb_test X32UsbAsio)
    add_test(NAME xusb_asio_host COMMAND xusb_test)
    add_executable(panel_test tests/panel.cpp tests/library.cpp tests/scene_paths.cpp src/resources/panel.rc)
    target_compile_definitions(panel_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(panel_test PRIVATE x32_remote x32_panel x32_media)
    add_test(NAME panel_and_settings COMMAND panel_test)
    add_test(NAME usb_recorder COMMAND panel_test --usb-recorder)
    add_test(NAME utility_effects COMMAND panel_test --utility-effects)
    add_test(NAME panel_modes COMMAND panel_test --panel-modes)
    add_test(NAME processing_controls COMMAND panel_test --processing)
    add_test(NAME osc_remote_updates COMMAND panel_test --osc-sync)
    add_test(NAME scene_lcd_udp_storage COMMAND panel_test --scene-paths)
    add_test(NAME library_controls COMMAND panel_test --library)
  endif()
endif()

if(APPLE AND BUILD_TESTING)
  include(cmake/macos-tests.cmake)
endif()
