cmake_minimum_required(VERSION 3.22)
project(BeadsPlugin VERSION 0.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  # Native Apple silicon by default; uncomment for a universal binary.
  # set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

option(BEADS_BUILD_PLUGIN "Build the AU/VST3 plugin" ON)
option(BEADS_BUILD_CHECK  "Build BeadsCheck, the host-less test of the plugin layer and the panel" OFF)

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.6
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# --- DSP core: vendored Beads/stmlib code + our JUCE-free wrapper, built with plain flags ---
add_library(beads_core STATIC
  src/BeadsEngine.cpp
  src/WavetableLoader.cpp
  third_party/beads/dsp/processor.cc
  third_party/beads/dsp/synth.cc
  third_party/beads/dsp/mu_law.cc
  third_party/beads/dsp/delay_clock.cc
  third_party/beads/dsp/delay_controller.cc
  third_party/beads/dsp/trigger_generator.cc
  third_party/beads/resources.cc
  third_party/stmlib/utils/random.cc
  third_party/stmlib/dsp/units.cc)
target_include_directories(beads_core PUBLIC src third_party)
target_compile_definitions(beads_core PRIVATE TEST=1)
set_target_properties(beads_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Some upstream headers rely on <cstdio>/<cstdlib>/<cmath> being pulled in transitively.
if(MSVC)
  target_compile_options(beads_core PRIVATE /FIcstdio /FIcstdlib /FIcmath)
else()
  target_compile_options(beads_core PRIVATE "SHELL:-include cstdio" "SHELL:-include cstdlib" "SHELL:-include cmath" -Wno-unused-local-typedef)
endif()

# The panel's fonts (built into the plugin so it looks and measures the same on every Mac and in the check).
juce_add_binary_data(BeadsFonts
  HEADER_NAME ThFontData.h
  NAMESPACE ThFontData
  SOURCES
    Fonts/SpaceGrotesk-Regular.ttf
    Fonts/SpaceGrotesk-Medium.ttf
    Fonts/Marcellus-Regular.ttf)

if(BEADS_BUILD_PLUGIN)
# Plugin formats: AU + VST3 (+ Standalone for quick testing).
set(FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND FORMATS AU)
endif()

juce_add_plugin(Beads
  COMPANY_NAME "particledots"
  PLUGIN_MANUFACTURER_CODE Ptdt
  PLUGIN_CODE Bead
  FORMATS ${FORMATS}
  PRODUCT_NAME "Thirty Heads"       # was "Unofficial Beads"; the plugin and manufacturer codes below are unchanged
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  AU_MAIN_TYPE kAudioUnitType_MusicEffect   # lets Logic route MIDI to it as a "MIDI-controlled effect"
  COPY_PLUGIN_AFTER_BUILD TRUE)

# --- The plugin ---
target_sources(Beads PRIVATE src/PluginProcessor.cpp src/PluginEditor.cpp src/Controls.cpp)
target_compile_definitions(Beads PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Beads PRIVATE
  beads_core
  BeadsFonts
  juce::juce_audio_utils
  juce::juce_recommended_config_flags
  juce::juce_recommended_warning_flags)
endif()

# --- Headless test of the DSP wrapper:  cmake --build build --target engine_test && build/engine_test ---
add_executable(engine_test EXCLUDE_FROM_ALL src/engine_test.cpp)
target_link_libraries(engine_test PRIVATE beads_core)
target_compile_definitions(engine_test PRIVATE TEST=1 BEADS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")

# --- Headless test of the strip's picture of the recording buffer ---
add_executable(picture_test EXCLUDE_FROM_ALL src/picture_test.cpp)
target_link_libraries(picture_test PRIVATE beads_core)
target_compile_definitions(picture_test PRIVATE TEST=1)

if(BEADS_BUILD_CHECK)
# --- BeadsCheck: a console program that runs the plugin layer (controls, saved state, the panel) without a host.
# It compiles the plugin's own source files, so what it checks is what Logic gets. Not part of the plugin.
#   cmake --build build --target BeadsCheck && build/BeadsCheck            (--snapshot <folder> writes pictures of the panel)
juce_add_console_app(BeadsCheck PRODUCT_NAME "BeadsCheck")
set_target_properties(BeadsCheck PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(BeadsCheck PRIVATE
  check/Check.cpp src/PluginProcessor.cpp src/PluginEditor.cpp src/Controls.cpp)
target_include_directories(BeadsCheck PRIVATE src)
target_compile_definitions(BeadsCheck PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ALSA=0 JUCE_JACK=0 JUCE_MODAL_LOOPS_PERMITTED=0
  BEADS_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/check/golden"
  JucePlugin_Name="Thirty Heads"
  JucePlugin_VersionString="${PROJECT_VERSION}")
target_link_libraries(BeadsCheck PRIVATE
  beads_core BeadsFonts
  juce::juce_audio_processors juce::juce_gui_basics
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
