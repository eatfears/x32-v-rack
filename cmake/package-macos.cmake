foreach(required IN ITEMS APP DRIVER OUTPUT VERSION)
  if(NOT DEFINED ${required})
    message(FATAL_ERROR "Missing ${required}")
  endif()
endforeach()
set(stage "${OUTPUT}/macos-package-root")
set(installer "${CMAKE_CURRENT_LIST_DIR}/macos-installer")
set(scripts "${OUTPUT}/macos-package-scripts")
file(REMOVE_RECURSE "${scripts}")
file(MAKE_DIRECTORY "${scripts}")
file(COPY "${installer}/postinstall" DESTINATION "${scripts}"
  FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
file(REMOVE_RECURSE "${stage}")
file(MAKE_DIRECTORY "${stage}/Applications" "${stage}/Library/Audio/Plug-Ins/HAL")
file(COPY "${APP}" DESTINATION "${stage}/Applications")
file(COPY "${DRIVER}" DESTINATION "${stage}/Library/Audio/Plug-Ins/HAL")
foreach(bundle IN ITEMS "${stage}/Applications/X32Rack.app" "${stage}/Library/Audio/Plug-Ins/HAL/X32Usb.driver")
  execute_process(COMMAND /usr/bin/codesign --force --sign - "${bundle}" RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Could not ad-hoc sign ${bundle}")
  endif()
endforeach()
set(components "${OUTPUT}/macos-package-components.plist")
file(WRITE "${components}" [=[<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><array>
<dict>
<key>RootRelativeBundlePath</key><string>Applications/X32Rack.app</string>
<key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/>
<key>BundleHasStrictIdentifier</key><true/>
<key>BundleOverwriteAction</key><string>upgrade</string>
</dict>
<dict>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/HAL/X32Usb.driver</string>
<key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/>
<key>BundleHasStrictIdentifier</key><true/>
<key>BundleOverwriteAction</key><string>upgrade</string>
</dict>
</array></plist>
]=])
execute_process(COMMAND /usr/bin/pkgbuild --root "${stage}" --identifier org.x32rack.emulator
  --component-plist "${components}"
  --scripts "${scripts}"
  --version "${VERSION}" --install-location / "${OUTPUT}/X32Rack-component.pkg"
  RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Could not create macOS installer")
endif()
configure_file("${installer}/Distribution.xml.in" "${OUTPUT}/macos-package-distribution.xml" @ONLY)
execute_process(COMMAND /usr/bin/productbuild
  --distribution "${OUTPUT}/macos-package-distribution.xml"
  --resources "${installer}/resources" --package-path "${OUTPUT}"
  "${OUTPUT}/X32Rack-${VERSION}-macOS.pkg" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Could not create macOS product installer")
endif()
