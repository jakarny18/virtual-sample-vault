cmake_minimum_required(VERSION 3.22)
project(VirtualSampleVault VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Runtime MSVC statique : le plugin se charge sans installer de redistribuable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(VSV_COPY_AFTER_BUILD "Copie le VST3 dans C:/Program Files/Common Files/VST3 (terminal administrateur)" OFF)
option(VSV_BUILD_TESTS "Compile les tests en console" OFF)
set(VSV_JUCE_PATH "" CACHE PATH "Copie locale de JUCE (vide = telechargement automatique)")

if(VSV_JUCE_PATH)
    add_subdirectory("${VSV_JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.18-security
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(VSV_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_FLAC=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

function(vsv_warnings_and_utf8 target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endfunction()

juce_add_binary_data(VSVAssets SOURCES Assets/VaultSans-Regular.ttf Assets/VaultSans-SemiBold.ttf)

juce_add_plugin(VirtualSampleVault
    COMPANY_NAME                "YouGlitch"
    BUNDLE_ID                   "com.youglitch.virtualsamplevault"
    PLUGIN_MANUFACTURER_CODE    Yglt
    PLUGIN_CODE                 Vsv1
    PRODUCT_NAME                "VirtualSampleVault"
    DESCRIPTION                 "Bibliotheque de samples virtuelle, en lecture seule"
    FORMATS                     VST3 Standalone
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES             Instrument Sampler
    COPY_PLUGIN_AFTER_BUILD     ${VSV_COPY_AFTER_BUILD})

set(VSV_CORE
    Source/Catalog.cpp
    Source/NameParser.cpp
    Source/Library.cpp
    Source/SampleView.cpp
    Source/PreviewEngine.cpp)

target_sources(VirtualSampleVault PRIVATE
    ${VSV_CORE}
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FilterPanel.cpp
    Source/SampleTable.cpp
    Source/PreviewBar.cpp
    Source/Theme.cpp)

target_compile_definitions(VirtualSampleVault PUBLIC ${VSV_DEFINITIONS})
vsv_warnings_and_utf8(VirtualSampleVault)

target_link_libraries(VirtualSampleVault
    PRIVATE
        VSVAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(VSV_BUILD_TESTS)
    juce_add_console_app(VSVTests PRODUCT_NAME "VSVTests")
    target_sources(VSVTests PRIVATE
        ${VSV_CORE}
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/FilterPanel.cpp
        Source/SampleTable.cpp
        Source/PreviewBar.cpp
        Source/Theme.cpp
        Tests/Main.cpp)
    target_include_directories(VSVTests PRIVATE Source)
    target_compile_definitions(VSVTests PRIVATE ${VSV_DEFINITIONS} JUCE_MODAL_LOOPS_PERMITTED=1)
    vsv_warnings_and_utf8(VSVTests)
    target_link_libraries(VSVTests PRIVATE
        VSVAssets
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_gui_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()
