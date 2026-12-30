cmake_minimum_required(VERSION 3.22)
project(VoiceMasterPro VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Runtime estatico: el plugin no depende del "Visual C++ Redistributable".
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(VMP_INSTALL_VST3 "Intentar copiar el VST3 a Common Files\\VST3" ON)
option(VMP_BUILD_TESTS  "Compilar las pruebas DSP de consola" OFF)

# JUCE: usa la carpeta local ./JUCE si existe; si no, la descarga.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.14
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(VoiceMasterPro
    PRODUCT_NAME "VOICE MASTER PRO"
    COMPANY_NAME "VoiceMaster Audio"
    BUNDLE_ID com.voicemaster.voicemasterpro
    PLUGIN_MANUFACTURER_CODE Vmst
    PLUGIN_CODE Vmp1
    FORMATS VST3 Standalone
    VST3_CATEGORIES Fx Dynamics EQ
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)   # la copia se hace abajo, sin romper el build

target_sources(VoiceMasterPro PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(VoiceMasterPro PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(VoiceMasterPro
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(MSVC)
    target_compile_options(VoiceMasterPro PUBLIC /utf-8)
endif()

if(WIN32 AND VMP_INSTALL_VST3)
    add_custom_command(TARGET VoiceMasterPro_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            "-DSRC=$<TARGET_FILE_DIR:VoiceMasterPro_VST3>/../.."
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallVst3.cmake"
        VERBATIM)
endif()

if(VMP_BUILD_TESTS)
    juce_add_console_app(VmpTests)
    target_sources(VmpTests PRIVATE Tests/DspTests.cpp)
    target_link_libraries(VmpTests PRIVATE VoiceMasterPro juce::juce_audio_utils juce::juce_dsp)
    target_compile_definitions(VmpTests PRIVATE
        $<TARGET_PROPERTY:VoiceMasterPro,COMPILE_DEFINITIONS>)
    target_include_directories(VmpTests PRIVATE
        $<TARGET_PROPERTY:VoiceMasterPro,INCLUDE_DIRECTORIES>)
endif()
