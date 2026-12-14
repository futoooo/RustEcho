cmake_minimum_required(VERSION 3.22)
project(RustEcho VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.8 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(RustEcho
  COMPANY_NAME "MyAudio"
  PLUGIN_MANUFACTURER_CODE Myau
  PLUGIN_CODE Rsec
  FORMATS VST3
  PRODUCT_NAME "Rust Echo")

target_sources(RustEcho PRIVATE Source/Plugin.cpp)
target_compile_definitions(RustEcho PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(RustEcho
  PRIVATE juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
