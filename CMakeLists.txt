cmake_minimum_required(VERSION 3.22)
project(DIGILORD VERSION 10.255.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Linux-only: disable optional X11 features whose dev headers may be absent on
# headless build boxes. No effect on macOS/Windows (these flags gate Linux code
# only), so the shipped macOS build is unaffected — this just lets the plugin
# compile for local verification here.
if(UNIX AND NOT APPLE)
  add_compile_definitions(
    JUCE_USE_XRANDR=0
    JUCE_USE_XINERAMA=0
    JUCE_USE_XCURSOR=0
    JUCE_USE_XRENDER=0
    JUCE_USE_XCOMPOSITE=0)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.4
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(DIGILORD
  COMPANY_NAME "Digiphex Electronics"
  BUNDLE_ID com.digiphex.digilord
  PLUGIN_MANUFACTURER_CODE Dgph
  PLUGIN_CODE Dgld
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD TRUE
  FORMATS AU VST3 Standalone
  PRODUCT_NAME "DIGILORD")

# Embedded drum-kit samples (KIT 7 = TR-707). Adds a BinaryData target.
juce_add_binary_data(DigilordSamples SOURCES
  Source/kits/kit7/kit7_kick.wav
  Source/kits/kit7/kit7_snare.wav
  Source/kits/kit7/kit7_midtom.wav
  Source/kits/kit7/kit7_rim.wav
  Source/kits/kit7/kit7_clap.wav
  Source/kits/kit7/kit7_chat.wav
  Source/kits/kit7/kit7_ohat.wav
  Source/kits/kit7/kit7_cowbell.wav
  Source/kits/kit8/kit8_kick.wav
  Source/kits/kit8/kit8_snare.wav
  Source/kits/kit8/kit8_midtom.wav
  Source/kits/kit8/kit8_rim.wav
  Source/kits/kit8/kit8_clap.wav
  Source/kits/kit8/kit8_chat.wav
  Source/kits/kit8/kit8_ohat.wav
  Source/kits/kit8/kit8_cowbell.wav
  Source/kits/kit9/kit9_kick.wav
  Source/kits/kit9/kit9_snare.wav
  Source/kits/kit9/kit9_midtom.wav
  Source/kits/kit9/kit9_rim.wav
  Source/kits/kit9/kit9_clap.wav
  Source/kits/kit9/kit9_chat.wav
  Source/kits/kit9/kit9_ohat.wav
  Source/kits/kit9/kit9_cowbell.wav
  Source/turntable.png)
set_target_properties(DigilordSamples PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
# Self-contained tracker-era pixel outline typeface.
juce_add_binary_data(DigilordClassicFont
  HEADER_NAME ClassicFontData.h
  NAMESPACE ClassicFontData
  SOURCES Source/ClassicFont/ClassicPixelRegular.ttf Source/ClassicFont/ClassicPixelBold.ttf)
set_target_properties(DigilordClassicFont PROPERTIES POSITION_INDEPENDENT_CODE TRUE)


target_sources(DIGILORD PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp)

target_compile_definitions(DIGILORD PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  DL_USE_OPENGL=0)   # OpenGL path disabled: its tiled texture cache dropped translucent
                     # playhead columns (drum cursor missing top rows, roll cursor missing
                     # its middle) and that survived continuous repainting. The software
                     # (CoreGraphics) renderer draws every cursor/note correctly. Re-enable
                     # only with a real fix for the GL translucent-overlay corruption.

# Link only what the plugin needs (avoids pulling juce_audio_devices/ALSA into
# the shared compile, so the VST3 target builds on headless Linux too).
target_link_libraries(DIGILORD
  PRIVATE
    DigilordSamples
    DigilordClassicFont
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_opengl
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The Standalone target needs an audio-device backend (CoreAudio/ASIO). We skip
# it on headless Linux (no ALSA dev headers), but link it on macOS/Windows so
# the Standalone build succeeds there. VST3/AU don't require it.
if(APPLE OR WIN32)
  target_link_libraries(DIGILORD PRIVATE juce::juce_audio_utils)
endif()

# ---- Offscreen editor render harness (Linux self-check only) ----
if(UNIX AND NOT APPLE AND DEFINED DL_RENDER)
  juce_add_console_app(dl_render PRODUCT_NAME "dl_render")
  target_sources(dl_render PRIVATE tools/render_main.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  target_compile_definitions(dl_render PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(dl_render PRIVATE
    DigilordSamples
    DigilordClassicFont
    juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics juce::juce_gui_extra
    juce::juce_graphics
    PUBLIC juce::juce_recommended_config_flags)
endif()
