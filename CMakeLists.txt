cmake_minimum_required(VERSION 3.22)
project(DIGILORD VERSION 10.399.0 LANGUAGES C CXX)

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
  Source/fonts/ChicagoFLF.ttf
  Source/fonts/Divine.ttf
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
  Source/turntable.png
  Source/btn/bd.png
  Source/btn/bounce.png
  Source/btn/cb.png
  Source/btn/ch.png
  Source/btn/clear.png
  Source/btn/copy.png
  Source/btn/custom.png
  Source/btn/gen.png
  Source/btn/gen1.png
  Source/btn/geninf.png
  Source/btn/half.png
  Source/btn/hc.png
  Source/btn/pencil.png
  Source/btn/save.png
  Source/btn/rev.png
  Source/btn/key_lock.png
  Source/btn/arp_on.png
  Source/btn/on_blue.png
  Source/btn/pp.png
  Source/btn/nav_left.png
  Source/btn/nav_right.png
  Source/btn/kit_7.png
  Source/btn/kit_8.png
  Source/btn/kit_9.png
  Source/btn/kit_ds.png
  Source/btn/m_off.png
  Source/btn/mt.png
  Source/btn/mute.png
  Source/btn/oh.png
  Source/btn/paste.png
  Source/btn/redo.png
  Source/btn/rs.png
  Source/btn/s_off.png
  Source/btn/sd.png
  Source/btn/smp.png
  Source/btn/solo.png
  Source/btn/straight.png
  Source/btn/sync.png
  Source/btn/t_play.png
  Source/btn/t_record.png
  Source/btn/t_reverse.png
  Source/btn/t_stop.png
  Source/btn/tape_1_16.png
  Source/btn/tape_1_2.png
  Source/btn/tape_1_4.png
  Source/btn/tape_1_8.png
  Source/btn/tape_1bar.png
  Source/btn/tl_play.png
  Source/btn/tl_record.png
  Source/btn/tl_reverse.png
  Source/btn/tl_stop.png
  Source/btn/triplet.png
  Source/btn/undo.png
  Source/btn/vinyl.png
  Source/btn/auto.png
  # Two-frame (off/on) Matched-Selector button pack (+ Four-Additions: mute_purple, rev_off, del_off, pp)
  Source/btn2/arp_on_off.png Source/btn2/arp_on_on.png
  Source/btn2/auto_off.png Source/btn2/auto_on.png
  Source/btn2/bd_off.png Source/btn2/bd_on.png
  Source/btn2/bounce_off.png Source/btn2/bounce_on.png
  Source/btn2/cb_off.png Source/btn2/cb_on.png
  Source/btn2/ch_off.png Source/btn2/ch_on.png
  Source/btn2/clear_off.png Source/btn2/clear_on.png
  Source/btn2/clr_off.png Source/btn2/clr_on.png
  Source/btn2/clr_smp_off.png Source/btn2/clr_smp_on.png
  Source/btn2/copy_off.png Source/btn2/copy_on.png
  Source/btn2/custom_off.png Source/btn2/custom_on.png
  Source/btn2/del_off_off.png Source/btn2/del_off_on.png
  Source/btn2/fm_edit_off.png Source/btn2/fm_edit_on.png
  Source/btn2/gate_off.png Source/btn2/gate_on.png
  Source/btn2/gen_off.png Source/btn2/gen_on.png
  Source/btn2/gen1_off.png Source/btn2/gen1_on.png
  Source/btn2/geninf_off.png Source/btn2/geninf_on.png
  Source/btn2/half_off.png Source/btn2/half_on.png
  Source/btn2/hc_off.png Source/btn2/hc_on.png
  Source/btn2/key_lock_off.png Source/btn2/key_lock_on.png
  Source/btn2/kit_7_off.png Source/btn2/kit_7_on.png
  Source/btn2/kit_8_off.png Source/btn2/kit_8_on.png
  Source/btn2/kit_9_off.png Source/btn2/kit_9_on.png
  Source/btn2/kit_ds_off.png Source/btn2/kit_ds_on.png
  Source/btn2/kit_fm_off.png Source/btn2/kit_fm_on.png
  Source/btn2/m_off_off.png Source/btn2/m_off_on.png
  Source/btn2/m_off_red_off.png Source/btn2/m_off_red_on.png
  Source/btn2/mt_off.png Source/btn2/mt_on.png
  Source/btn2/mem_off.png Source/btn2/mem_on.png
  Source/btn2/mute_off.png Source/btn2/mute_on.png
  Source/btn2/mute_purple_off.png Source/btn2/mute_purple_on.png
  Source/btn2/mute_red_off.png Source/btn2/mute_red_on.png
  Source/btn2/nav_left_off.png Source/btn2/nav_left_on.png
  Source/btn2/nav_right_off.png Source/btn2/nav_right_on.png
  Source/btn2/oh_off.png Source/btn2/oh_on.png
  Source/btn2/on_blue_off.png Source/btn2/on_blue_on.png
  Source/btn2/paste_off.png Source/btn2/paste_on.png
  Source/btn2/pencil_off.png Source/btn2/pencil_on.png
  Source/btn2/pp_off.png Source/btn2/pp_on.png
  Source/btn2/rand_off.png Source/btn2/rand_on.png
  Source/btn2/redo_off.png Source/btn2/redo_on.png
  Source/btn2/reset_off.png Source/btn2/reset_on.png
  Source/btn2/rev_off.png Source/btn2/rev_on.png
  Source/btn2/rev_off_off.png Source/btn2/rev_off_on.png
  Source/btn2/rs_off.png Source/btn2/rs_on.png
  Source/btn2/s_off_off.png Source/btn2/s_off_on.png
  Source/btn2/save_off.png Source/btn2/save_on.png
  Source/btn2/sd_off.png Source/btn2/sd_on.png
  Source/btn2/smp_off.png Source/btn2/smp_on.png
  Source/btn2/smpl_off.png Source/btn2/smpl_on.png
  Source/btn2/solo_off.png Source/btn2/solo_on.png
  Source/btn2/straight_off.png Source/btn2/straight_on.png
  Source/btn2/sync_off.png Source/btn2/sync_on.png
  Source/btn2/t_play_off.png Source/btn2/t_play_on.png
  Source/btn2/t_record_off.png Source/btn2/t_record_on.png
  Source/btn2/t_reverse_off.png Source/btn2/t_reverse_on.png
  Source/btn2/t_stop_off.png Source/btn2/t_stop_on.png
  Source/btn2/tape_1_16_off.png Source/btn2/tape_1_16_on.png
  Source/btn2/tape_1_2_off.png Source/btn2/tape_1_2_on.png
  Source/btn2/tape_1_4_off.png Source/btn2/tape_1_4_on.png
  Source/btn2/tape_1_8_off.png Source/btn2/tape_1_8_on.png
  Source/btn2/tape_1bar_off.png Source/btn2/tape_1bar_on.png
  Source/btn2/tl_play_off.png Source/btn2/tl_play_on.png
  Source/btn2/tl_record_off.png Source/btn2/tl_record_on.png
  Source/btn2/tl_reverse_off.png Source/btn2/tl_reverse_on.png
  Source/btn2/tl_stop_off.png Source/btn2/tl_stop_on.png
  Source/btn2/triplet_off.png Source/btn2/triplet_on.png
  Source/btn2/undo_off.png Source/btn2/undo_on.png
  Source/btn2/vinyl_off.png Source/btn2/vinyl_on.png
  Source/btn2/vinyl_tape_switch_off.png Source/btn2/vinyl_tape_switch_on.png)
set_target_properties(DigilordSamples PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(DIGILORD PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp
  Source/SmpStretch.cpp)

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
  target_sources(dl_render PRIVATE tools/render_main.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/SmpStretch.cpp)
  target_compile_definitions(dl_render PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(dl_render PRIVATE
    DigilordSamples
    juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics juce::juce_gui_extra
    juce::juce_graphics
    PUBLIC juce::juce_recommended_config_flags)
endif()
