add_executable(macos_test tests/macos.mm src/platform/macos/xusb_card.cpp)
target_compile_options(macos_test PRIVATE -fobjc-arc)
target_link_libraries(macos_test PRIVATE x32_remote x32_media x32_input_files "-framework ImageIO")
add_dependencies(macos_test X32Usb)
add_test(NAME macos_panel COMMAND macos_test panel)
add_test(NAME macos_recorder COMMAND macos_test recorder)
add_test(NAME macos_osc COMMAND macos_test osc)
add_test(NAME macos_virtual_xusb COMMAND macos_test xusb "$<TARGET_BUNDLE_DIR:X32Usb>")

add_executable(macos_audio_test tests/macos_audio.mm src/audio/physical_audio.cpp
  src/platform/macos/channel_names.cpp src/platform/macos/xusb_card.cpp)
target_compile_options(macos_audio_test PRIVATE -fobjc-arc)
target_link_libraries(macos_audio_test PRIVATE x32_core x32_platform rtaudio)
add_test(NAME macos_audio_devices COMMAND macos_audio_test)
