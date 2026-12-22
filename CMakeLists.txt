cmake_minimum_required(VERSION 3.22)

if(APPLE)
    # universal binary (Apple Silicon + Intel), runs on macOS 10.15+
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Target architectures")
endif()

project(Kanna VERSION 1.2.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# static MSVC runtime: the plug-in does not depend on a VC++ redistributable being installed
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# JUCE: an existing checkout given with -DKANNA_JUCE_DIR=..., else ./JUCE, else fetch JUCE 9.0.6
set(KANNA_JUCE_DIR "" CACHE PATH "Existing JUCE checkout to build against (optional)")
if(KANNA_JUCE_DIR AND EXISTS "${KANNA_JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${KANNA_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(KANNA_FORMATS VST3)
if(APPLE)
    list(APPEND KANNA_FORMATS AU)
endif()

juce_add_plugin(Kanna
    COMPANY_NAME "Osamuyuu"
    PRODUCT_NAME "Kanna"
    PLUGIN_MANUFACTURER_CODE Rply
    PLUGIN_CODE Knn1
    FORMATS ${KANNA_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx EQ
    AU_MAIN_TYPE kAudioUnitType_Effect
    BUNDLE_ID com.osamuyuu.kanna
    DESCRIPTION "Three-band EQ that adds harmonics in proportion to the cut, with a small boost per band and a tube stage"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

set(KANNA_SOURCES
    Source/KannaDsp.cpp
    Source/Params.cpp
    Source/PluginProcessor.cpp
    Source/KannaTheme.cpp
    Source/KannaLookAndFeel.cpp
    Source/Faceplate.cpp
    Source/Widgets.cpp
    Source/PluginEditor.cpp)

target_sources(Kanna PRIVATE ${KANNA_SOURCES})

target_compile_definitions(Kanna
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

target_compile_options(Kanna PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

target_link_libraries(Kanna
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------- test tools (not shipped)
option(KANNA_BUILD_TOOLS "Build the test host / UI snapshot tools" ON)
if(KANNA_BUILD_TOOLS)
    juce_add_console_app(KannaHost PRODUCT_NAME "KannaHost")
    target_sources(KannaHost PRIVATE tools/KannaHost.cpp)
    if(WIN32)
        target_sources(KannaHost PRIVATE tools/KannaToolArgs.cpp)
    endif()
    target_compile_definitions(KannaHost PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
                               JUCE_MODAL_LOOPS_PERMITTED=1)
    if(APPLE)
        target_compile_definitions(KannaHost PRIVATE JUCE_PLUGINHOST_AU=1)
        target_link_libraries(KannaHost PRIVATE "-framework CoreAudioKit")
    endif()
    target_compile_options(KannaHost PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(KannaHost PRIVATE juce::juce_audio_processors juce::juce_audio_formats
                          PUBLIC juce::juce_recommended_config_flags)

    juce_add_console_app(KannaUiShot PRODUCT_NAME "KannaUiShot")
    target_sources(KannaUiShot PRIVATE tools/KannaUiShot.cpp ${KANNA_SOURCES})
    if(WIN32)
        target_sources(KannaUiShot PRIVATE tools/KannaToolArgs.cpp)
    endif()
    target_compile_definitions(KannaUiShot PRIVATE "JucePlugin_Name=\"Kanna\"" "JucePlugin_VersionString=\"${PROJECT_VERSION}\""
                               JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_compile_options(KannaUiShot PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(KannaUiShot PRIVATE juce::juce_audio_utils juce::juce_dsp
                          PUBLIC juce::juce_recommended_config_flags)
endif()
