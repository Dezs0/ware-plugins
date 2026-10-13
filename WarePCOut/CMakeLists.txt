cmake_minimum_required(VERSION 3.22)
project(WarePCOut VERSION 1.0.0)

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(APPLE)
    set(WARE_COPY_AFTER_BUILD TRUE)
else()
    set(WARE_COPY_AFTER_BUILD FALSE)
endif()

add_subdirectory(JUCE)

juce_add_plugin(WarePCOut
    COMPANY_NAME "Benja"
    PLUGIN_MANUFACTURER_CODE Bnja
    PLUGIN_CODE WPco
    FORMATS VST3 AU
    PRODUCT_NAME "Ware PC Out"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Tools
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD ${WARE_COPY_AFTER_BUILD})

target_sources(WarePCOut PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_features(WarePCOut PRIVATE cxx_std_17)

target_compile_definitions(WarePCOut PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(WarePCOut
    PRIVATE juce::juce_audio_utils juce::juce_audio_devices
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
