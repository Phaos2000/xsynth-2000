cmake_minimum_required(VERSION 3.25)
project(xsynth_native_host_ab LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "This benchmark requires the Windows x64 MSVC toolchain")
endif()

set(XSYNTH_CANDIDATE_SOURCE "" CACHE PATH "Exact candidate checkout used for public VST3 SDK and parameter definitions")
set(sdk "${XSYNTH_CANDIDATE_SOURCE}/external/vst3sdk")
set(port "${XSYNTH_CANDIDATE_SOURCE}/expansion/port")
if(NOT EXISTS "${sdk}/CMakeLists.txt" OR NOT EXISTS "${port}/Core.h")
  message(FATAL_ERROR "Set XSYNTH_CANDIDATE_SOURCE to the candidate checkout root")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "Static runtime" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${sdk}" vst3sdk)

add_executable(xsynth_native_host_ab NativeHostAB.cpp
  "${sdk}/public.sdk/source/common/memorystream.cpp"
  "${sdk}/public.sdk/source/vst/hosting/module_win32.cpp")
target_include_directories(xsynth_native_host_ab PRIVATE "${port}")
target_compile_definitions(xsynth_native_host_ab PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(xsynth_native_host_ab PRIVATE /EHsc)
target_link_options(xsynth_native_host_ab PRIVATE /STACK:8388608)
target_link_libraries(xsynth_native_host_ab PRIVATE sdk_hosting shell32 ole32 uuid)
