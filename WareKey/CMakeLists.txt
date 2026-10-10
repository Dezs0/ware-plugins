cmake_minimum_required(VERSION 3.22)
project(WareKey VERSION 1.0.0)

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# Windows: runtime de C++ incluido en el plugin (no hace falta instalar Visual C++ Redistributable).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Copiar a la carpeta de plugins solo en Mac; en Windows requiere permisos de administrador.
if(APPLE)
    set(WARE_COPY_AFTER_BUILD TRUE)
else()
    set(WARE_COPY_AFTER_BUILD FALSE)
endif()

add_subdirectory(JUCE)

juce_add_plugin(WareKey
    COMPANY_NAME "Benja"
    PLUGIN_MANUFACTURER_CODE Bnja
    PLUGIN_CODE WKey
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Ware BPM Key"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Analyzer
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD ${WARE_COPY_AFTER_BUILD})

target_sources(WareKey PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_features(WareKey PRIVATE cxx_std_17)

target_compile_definitions(WareKey PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1)

target_link_libraries(WareKey
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

option(WARE_BUILD_TESTS "Build the offline render test" OFF)
if(WARE_BUILD_TESTS)
    juce_add_console_app(RenderTest PRODUCT_NAME "RenderTest")
    target_sources(RenderTest PRIVATE
        Tests/RenderTest.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)
    target_compile_features(RenderTest PRIVATE cxx_std_17)
    target_compile_definitions(RenderTest PRIVATE
        JucePlugin_Name="Ware BPM Key"
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(RenderTest PRIVATE
        juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
