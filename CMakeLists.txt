cmake_minimum_required(VERSION 3.22)
project(PitcherClone VERSION 1.3.0)

# JUCE via FetchContent
include(FetchContent)
FetchContent_Declare(
  JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 7.0.12
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(PitcherClone
    COMPANY_NAME "FLResearchClone"
    COMPANY_WEBSITE "https://github.com/JOSW3dev"
    COMPANY_EMAIL "dev@example.com"
    PLUGIN_MANUFACTURER_CODE FlCo
    PLUGIN_CODE PitC
    FORMATS VST3 Standalone
    PRODUCT_NAME "PitcherClone"
    DESCRIPTION "Pitch correction clone similar to FL Pitcher 1.3.0 - YIN detection + scale quantizer + phase vocoder"
    VERSION "1.3.0"
    COPY_PLUGIN_AFTER_BUILD FALSE
)

juce_generate_juce_header(PitcherClone)

target_sources(PitcherClone PRIVATE
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PitchDetector.h
    src/ScaleQuantizer.h
    src/PitchShifter.h
)

target_compile_definitions(PitcherClone PRIVATE
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(PitcherClone PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_audio_processors
)

# Optimizaciones
if (MSVC)
    target_compile_options(PitcherClone PRIVATE /W4)
else()
    target_compile_options(PitcherClone PRIVATE -Wall -Wextra -Wpedantic)
endif()
