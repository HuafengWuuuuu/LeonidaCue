cmake_minimum_required(VERSION 3.20)
project(LeonidaCueNative LANGUAGES C CXX)
find_path(VISE_DIR vise.h REQUIRED)
add_library(LeonidaAudioBridge MODULE src/bridge.cpp third_party/minhook/src/buffer.c
    third_party/minhook/src/hook.c third_party/minhook/src/trampoline.c
    third_party/minhook/src/hde/hde64.c)
target_include_directories(LeonidaAudioBridge PRIVATE "${VISE_DIR}" third_party/minhook/include)
target_compile_features(LeonidaAudioBridge PRIVATE cxx_std_20)
set_target_properties(LeonidaAudioBridge PROPERTIES PREFIX "" SUFFIX ".asi" MSVC_RUNTIME_LIBRARY MultiThreaded)

if(MSVC)
  target_compile_options(LeonidaAudioBridge PRIVATE /utf-8)
endif()
