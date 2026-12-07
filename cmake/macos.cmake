enable_language(OBJCXX)
set(CMAKE_OBJCXX_STANDARD 17)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
# RtAudio 6 otherwise encodes CoreAudio names with CFStringGetSystemEncoding().
target_compile_definitions(rtaudio PRIVATE UNICODE _UNICODE)
add_library(x32_platform STATIC src/platform/macos/native.mm)
target_include_directories(x32_platform PUBLIC src)
target_compile_definitions(x32_platform PRIVATE X32_RESOURCE_DIR="${PROJECT_SOURCE_DIR}/src/resources")
target_compile_options(x32_platform PRIVATE -fobjc-arc)
target_link_libraries(x32_platform PUBLIC "-framework Cocoa" "-framework CoreGraphics" "-framework CoreText" "-framework ImageIO")
target_link_libraries(x32_console PUBLIC x32_platform)
target_link_libraries(x32_console PRIVATE "-framework SystemConfiguration" "-framework CoreFoundation")
file(GLOB_RECURSE X32_IMAGES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/resources/rack/*.png" "${PROJECT_SOURCE_DIR}/src/resources/lcd/*.png" "${PROJECT_SOURCE_DIR}/src/resources/lcd/*.jpg")
foreach(resource IN LISTS X32_IMAGES)
  file(RELATIVE_PATH resource_path "${PROJECT_SOURCE_DIR}/src/resources" "${resource}")
  get_filename_component(resource_dir "${resource_path}" DIRECTORY)
  set_source_files_properties("${resource}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${resource_dir}")
endforeach()
set_source_files_properties(src/console/factory_presets.txt PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set(X32_APP_ICON "${PROJECT_SOURCE_DIR}/src/resources/rack/x32-rack.icns")
set_source_files_properties("${X32_APP_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(X32Rack MACOSX_BUNDLE
  src/platform/macos/app.mm src/platform/macos/connections.mm src/platform/macos/channel_names.cpp src/audio/xusb_card.cpp
  src/audio/monitor.cpp src/audio/physical_audio.cpp ${X32_IMAGES} ${X32_APP_ICON} src/console/factory_presets.txt)
target_compile_options(X32Rack PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
target_link_libraries(X32Rack PRIVATE x32_panel x32_remote x32_media x32_input_files rtaudio "-framework AudioUnit" "-framework CoreAudio" "-framework CoreMIDI" "-framework AVFoundation" "-framework UniformTypeIdentifiers" "-framework QuartzCore")
set_target_properties(X32Rack PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/src/platform/macos/Info.plist.in" MACOSX_BUNDLE_BUNDLE_NAME "X32 Rack" MACOSX_BUNDLE_GUI_IDENTIFIER "org.x32rack.emulator" MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
install(TARGETS X32Rack BUNDLE DESTINATION .)

add_library(X32Usb MODULE src/platform/macos/xusb_driver.cpp)
target_include_directories(X32Usb PRIVATE src "${PROJECT_BINARY_DIR}/generated")
target_compile_options(X32Usb PRIVATE -fblocks)
target_link_libraries(X32Usb PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
set_target_properties(X32Usb PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION driver PREFIX "" MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/src/platform/macos/DriverInfo.plist.in")
install(TARGETS X32Usb LIBRARY DESTINATION Library/Audio/Plug-Ins/HAL COMPONENT VirtualAudio)
add_dependencies(X32Rack X32Usb)

add_custom_target(macos-package
  COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_BUNDLE_DIR:X32Rack>" "-DDRIVER=$<TARGET_BUNDLE_DIR:X32Usb>"
    "-DOUTPUT=${PROJECT_BINARY_DIR}" "-DVERSION=${PROJECT_VERSION}" -P "${PROJECT_SOURCE_DIR}/cmake/package-macos.cmake"
  DEPENDS X32Rack X32Usb
  COMMENT "Package X32 Rack and virtual X-USB for local installation")
