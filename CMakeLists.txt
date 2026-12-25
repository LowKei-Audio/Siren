cmake_minimum_required(VERSION 3.22)

project(Siren VERSION 1.3.0 LANGUAGES C CXX)

# Product identity, shared by the plug-in and the plug-in tests (so the tests check the real values).
set(SIREN_PRODUCT_NAME "Siren")
set(SIREN_COMPANY_NAME "LowKei Audio")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime: end users do not need the VC++ redistributable,
# a common cause of "plugin failed to load" in FL Studio and Serato.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Deterministic floating point: never fuse a*b+c into a multiply-add (FMA).
# When the target CPU has FMA, GCC fuses by default (-ffp-contract=fast) and may fuse
# differently in different inlined copies of the same code, so identical inputs stop
# giving bit-identical outputs. Siren promises bit-exact repeatability (playback ==
# bounce, any block size), so fusion is off for every target. MSVC does not fuse
# unless asked (/fp:contract), so it needs nothing here.
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

option(SIREN_BUILD_PLUGIN "Build the JUCE plugin targets (VST3 + CLAP + Standalone)" ON)
option(SIREN_BUILD_CLAP   "Add the CLAP format (clap-juce-extensions)" ON)
option(SIREN_BUILD_TESTS  "Build the unit tests" ON)

# ---------------------------------------------------------------------------
# DSP core: plain C++, no JUCE. Unit-tested on its own; the plugin wraps it.
# ---------------------------------------------------------------------------
add_library(SirenDSP STATIC
    Source/DSP/SirenEngine.cpp
    Source/DSP/VoiceEngine.cpp
    Source/DSP/ChordListener.cpp
    Source/DSP/HeatShield.cpp)

target_include_directories(SirenDSP PUBLIC Source)
set_target_properties(SirenDSP PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Beat Link (1.1.0): the beat from Siren Link to every Siren through OS shared memory
# (no sidechain routing; Serato Studio has none). JUCE-free, so the DSP tests cover it.
add_library(SirenLink STATIC Source/Link/BeatLink.cpp)
target_include_directories(SirenLink PUBLIC Source)
set_target_properties(SirenLink PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(UNIX AND NOT APPLE)
    target_link_libraries(SirenLink PUBLIC rt)   # shm_open on older glibc
endif()

if(MSVC)
    target_compile_options(SirenDSP PRIVATE /W4)
    target_compile_options(SirenLink PRIVATE /W4)
else()
    target_compile_options(SirenDSP PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(SirenLink PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Plugin (JUCE 8, same version as the rest of the LowKei Audio family)
# ---------------------------------------------------------------------------
if(SIREN_BUILD_PLUGIN)
    # Point SIREN_JUCE_PATH / SIREN_CLAP_JUCE_PATH at local checkouts to skip the downloads.
    set(SIREN_JUCE_PATH "" CACHE PATH "Optional local JUCE checkout")
    set(SIREN_CLAP_JUCE_PATH "" CACHE PATH "Optional local clap-juce-extensions checkout")

    include(FetchContent)
    if(SIREN_JUCE_PATH)
        add_subdirectory(${SIREN_JUCE_PATH} JUCE)
    else()
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG        8.0.15
            GIT_SHALLOW    ON)
        FetchContent_MakeAvailable(JUCE)
    endif()

    if(SIREN_BUILD_CLAP)
        if(SIREN_CLAP_JUCE_PATH)
            add_subdirectory(${SIREN_CLAP_JUCE_PATH} clap-juce-extensions EXCLUDE_FROM_ALL)
        else()
            # Pinned commit (same as Nuclear Fission): the 0.26.0 release predates JUCE 8.0.11's
            # juce_audio_processors_headless split and fails to compile with 8.0.15.
            FetchContent_Declare(clap-juce-extensions
                GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
                GIT_TAG        7adee3a1bd4684d4caa5601100e364abccff4b4d
                GIT_SUBMODULES_RECURSE ON)
            FetchContent_MakeAvailable(clap-juce-extensions)
        endif()
    endif()

    # Shared plugin-layer sources (used by the plugin and its test app).
    set(SIREN_PLUGIN_SOURCES
        Source/PluginProcessor.cpp
        Source/Params/ParameterLayout.cpp
        Source/State/StateSchema.cpp
        Source/State/MidiLearn.cpp
        Source/Presets/PresetManager.cpp
        Source/Presets/FactoryPresets.cpp
        Source/Audition/AuditionPlayer.cpp)

    set(SIREN_UI_SOURCES
        Source/PluginEditor.cpp
        Source/UI/Theme.cpp
        Source/UI/SirenLookAndFeel.cpp
        Source/UI/Controls.cpp
        Source/UI/HeaderBar.cpp
        Source/UI/SirenSongView.cpp
        Source/UI/ModuleViews.cpp
        Source/UI/MotionViews.cpp
        Source/UI/PresetBrowser.cpp
        Source/UI/AuditionStrip.cpp)

    juce_add_plugin(Siren
        COMPANY_NAME              "${SIREN_COMPANY_NAME}"   # vendor shown in DAW plugin lists
        COMPANY_WEBSITE           "https://lkshot.com"
        BUNDLE_ID                 com.lowkei.siren
        PLUGIN_MANUFACTURER_CODE  Lwki              # shared by every LowKei Audio plugin
        PLUGIN_CODE               Sirn              # permanent once released
        PRODUCT_NAME              "${SIREN_PRODUCT_NAME}"
        FORMATS                   VST3 Standalone
        IS_SYNTH                  FALSE
        NEEDS_MIDI_INPUT          TRUE              # MIDI Chord / MIDI Notes modes + MIDI learn
        NEEDS_MIDI_OUTPUT         TRUE              # 1.3.0: the harmonies as MIDI notes (off by default)
        IS_MIDI_EFFECT            FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        VST3_CATEGORIES           Fx Pitch Shift
        COPY_PLUGIN_AFTER_BUILD   FALSE)

    target_sources(Siren PRIVATE ${SIREN_PLUGIN_SOURCES} ${SIREN_UI_SOURCES})

    target_compile_definitions(Siren PUBLIC
        JUCE_USE_MP3AUDIOFORMAT=1      # standalone audition players open MP3 vocals and beats
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(Siren
        PRIVATE
            SirenDSP
            SirenLink
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    if(SIREN_BUILD_CLAP)
        clap_juce_extensions_plugin(TARGET Siren
            CLAP_ID       "com.lowkei.siren"
            CLAP_FEATURES audio-effect pitch-shifter stereo)
    endif()

    # -----------------------------------------------------------------------
    # Siren Link (1.1.0): the companion on the beat's track. Passes audio through
    # untouched and shares it with every Siren over Beat Link (Source/Link).
    # -----------------------------------------------------------------------
    set(SIREN_LINK_PLUGIN_SOURCES
        Source/LinkPlugin/LinkProcessor.cpp
        Source/LinkPlugin/LinkEditor.cpp)
    set(SIREN_LINK_UI_SOURCES
        Source/UI/Theme.cpp
        Source/UI/SirenLookAndFeel.cpp)

    juce_add_plugin(SirenLinkPlugin
        COMPANY_NAME              "${SIREN_COMPANY_NAME}"
        COMPANY_WEBSITE           "https://lkshot.com"
        BUNDLE_ID                 com.lowkei.sirenlink
        PLUGIN_MANUFACTURER_CODE  Lwki
        PLUGIN_CODE               SrnL              # permanent once released
        PRODUCT_NAME              "Siren Link"
        FORMATS                   VST3
        IS_SYNTH                  FALSE
        NEEDS_MIDI_INPUT          FALSE
        NEEDS_MIDI_OUTPUT         FALSE
        IS_MIDI_EFFECT            FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        VST3_CATEGORIES           Fx Tools
        COPY_PLUGIN_AFTER_BUILD   FALSE)

    target_sources(SirenLinkPlugin PRIVATE ${SIREN_LINK_PLUGIN_SOURCES} ${SIREN_LINK_UI_SOURCES})
    target_compile_definitions(SirenLinkPlugin PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(SirenLinkPlugin
        PRIVATE
            SirenDSP
            SirenLink
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    if(SIREN_BUILD_CLAP)
        clap_juce_extensions_plugin(TARGET SirenLinkPlugin
            CLAP_ID       "com.lowkei.sirenlink"
            CLAP_FEATURES audio-effect utility analyzer stereo)
    endif()

    # Plugin-level tests: real processor + editor, no host.
    if(SIREN_BUILD_TESTS)
        juce_add_console_app(SirenPluginTests PRODUCT_NAME "SirenPluginTests")
        target_sources(SirenPluginTests PRIVATE Tests/PluginTests.cpp ${SIREN_PLUGIN_SOURCES} ${SIREN_UI_SOURCES} ${SIREN_LINK_PLUGIN_SOURCES})
        target_include_directories(SirenPluginTests PRIVATE Source)
        target_compile_definitions(SirenPluginTests PRIVATE
            JucePlugin_Name="${SIREN_PRODUCT_NAME}"
            JucePlugin_Manufacturer="${SIREN_COMPANY_NAME}"
            JucePlugin_VersionString="${PROJECT_VERSION}"
            JUCE_MODAL_LOOPS_PERMITTED=1   # tests pump the message loop (latency updates, MIDI learn timer)
            SIREN_LINK_NO_ENTRY=1          # Siren Link's processor is tested in the same binary as Siren's
            JUCE_USE_MP3AUDIOFORMAT=1
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0)
        target_link_libraries(SirenPluginTests PRIVATE
            SirenDSP
            SirenLink
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags)
    endif()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(SIREN_BUILD_TESTS)
    enable_testing()
    add_executable(SirenTests Tests/DspTests.cpp)
    target_link_libraries(SirenTests PRIVATE SirenDSP SirenLink)
    add_test(NAME SirenDSP COMMAND SirenTests)

    if(SIREN_BUILD_PLUGIN)
        add_test(NAME SirenPlugin COMMAND SirenPluginTests)
    endif()

    # Verdicts of the Linux pluginval wrapper (tools/run_pluginval_linux.py), checked
    # against real gdb logs. Needs only Python, so it runs in every CI job.
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME PluginvalVerdicts
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Tests/test_run_pluginval_linux.py)
    endif()
endif()
