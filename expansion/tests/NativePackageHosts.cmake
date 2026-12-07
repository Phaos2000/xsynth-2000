# These hosts load the extracted package through the platform loader. Do not link the synth.
if(UNIX AND TARGET sdk_hosting)
  set(_xsynth_host_sdk "${VST3_SDK_ROOT}/public.sdk/source")
  if(APPLE)
    enable_language(OBJCXX)
    set(_xsynth_module "${_xsynth_host_sdk}/vst/hosting/module_mac.mm")
    set_source_files_properties("${_xsynth_module}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  else()
    set(_xsynth_module "${_xsynth_host_sdk}/vst/hosting/module_linux.cpp")
  endif()
  add_executable(xsynth_vst3_package_host EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/Vst3PackageHost.cpp"
    "${_xsynth_module}"
    "${_xsynth_host_sdk}/common/memorystream.cpp"
    "${_xsynth_host_sdk}/vst/vstpresetfile.cpp")
  target_link_libraries(xsynth_vst3_package_host PRIVATE sdk_hosting ${CMAKE_DL_LIBS})
  if(APPLE)
    target_link_libraries(xsynth_vst3_package_host PRIVATE "-framework Cocoa")
    add_executable(xsynth_au_package_host EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/AuPackageHost.mm")
    set_target_properties(xsynth_vst3_package_host xsynth_au_package_host PROPERTIES
      OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_compile_options(xsynth_au_package_host PRIVATE -fno-objc-arc)
    target_link_libraries(xsynth_au_package_host PRIVATE "-framework AudioUnit" "-framework AudioToolbox" "-framework CoreAudioKit" "-framework Cocoa")
  endif()
endif()
