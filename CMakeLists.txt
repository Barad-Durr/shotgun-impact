cmake_minimum_required(VERSION 3.22)

# Mac: one build that works on both Apple Silicon and Intel Macs
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()
# Windows: link the C++ runtime statically, so users do not need to install anything extra
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(GunshotBuilder VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# On a Mac, copy the finished plugin into the plugin folders automatically (not on build servers).
if(APPLE)
    option(SGI_COPY "Copy plugin to the system plugin folders after build" ON)
else()
    option(SGI_COPY "Copy plugin to the system plugin folders after build" OFF)
endif()

if(APPLE)
    set(SGI_FORMATS AU VST3)
else()
    set(SGI_FORMATS VST3)
endif()

juce_add_plugin(GunshotBuilder
    COMPANY_NAME "Alien Audio"
    BUNDLE_ID com.alienaudio.gunshotbuilder
    PLUGIN_MANUFACTURER_CODE Alna
    PLUGIN_CODE Sgi1
    FORMATS ${SGI_FORMATS}
    PRODUCT_NAME "Gunshot Builder"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx
    COPY_PLUGIN_AFTER_BUILD ${SGI_COPY})

target_sources(GunshotBuilder PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(GunshotBuilder PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(GunshotBuilder
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
