add_executable(macos_encoder_scroll_test tests/macos_encoder_scroll.cpp)
target_include_directories(macos_encoder_scroll_test PRIVATE src)
add_test(NAME macos_encoder_scroll COMMAND macos_encoder_scroll_test)

add_executable(macos_test tests/macos.mm src/audio/xusb_card.cpp
  src/audio/monitor.cpp src/audio/physical_audio.cpp src/platform/macos/channel_names.cpp)
target_compile_options(macos_test PRIVATE -fobjc-arc)
target_link_libraries(macos_test PRIVATE x32_usb_status x32_audio_engine x32_panel x32_remote x32_media x32_input_files rtaudio "-framework ImageIO")
add_dependencies(macos_test X32Usb)
add_test(NAME macos_panel COMMAND macos_test panel)
add_executable(macos_graphics_test tests/macos_graphics.mm)
target_link_libraries(macos_graphics_test PRIVATE x32_panel)
add_test(NAME macos_graphics COMMAND macos_graphics_test)
add_test(NAME macos_recorder COMMAND macos_test recorder)
add_test(NAME macos_osc COMMAND macos_test osc)
add_test(NAME macos_virtual_xusb COMMAND macos_test xusb "$<TARGET_BUNDLE_DIR:X32Usb>")

add_executable(macos_audio_test tests/macos_audio.mm src/audio/physical_audio.cpp
  src/platform/macos/channel_names.cpp src/audio/xusb_card.cpp)
target_compile_options(macos_audio_test PRIVATE -fobjc-arc)
target_link_libraries(macos_audio_test PRIVATE x32_audio_engine x32_platform rtaudio)
add_test(NAME macos_audio_devices COMMAND macos_audio_test)
