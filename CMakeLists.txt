cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET 10.13 CACHE STRING "Minimum macOS version")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "Runtime Library")

project(SUBLIME7 VERSION 2.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SUBLIME7_CLAP "Build the CLAP plugin" ON)
option(SUBLIME7_COPY_AFTER_BUILD "Install the plugins into the user plugin folders after building" OFF)
option(SUBLIME7_PRIVATE_SKIN "Personal build: classic look under its own name and IDs (never distribute)" OFF)

if(SUBLIME7_PRIVATE_SKIN)
    set(SUBLIME7_NAME "Sublime7 Private")
    set(SUBLIME7_CODE Sb7P)
    set(SUBLIME7_ID com.github.chmaha.sublime7.private)
else()
    set(SUBLIME7_NAME "Sublime7")
    set(SUBLIME7_CODE Sub7)
    set(SUBLIME7_ID com.github.chmaha.sublime7)
endif()

if(UNIX AND NOT APPLE)
    set(SUBLIME7_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE")
    set(SUBLIME7_JUCE_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/juce-linux-normal-cursor.patch")
    execute_process(COMMAND patch --binary -p1 -R -s -f --dry-run -i "${SUBLIME7_JUCE_PATCH}" WORKING_DIRECTORY "${SUBLIME7_JUCE}"
                    RESULT_VARIABLE SUBLIME7_JUCE_DONE OUTPUT_QUIET ERROR_QUIET)
    if(NOT SUBLIME7_JUCE_DONE EQUAL 0)
        execute_process(COMMAND patch --binary -p1 -N -s -i "${SUBLIME7_JUCE_PATCH}" WORKING_DIRECTORY "${SUBLIME7_JUCE}"
                        RESULT_VARIABLE SUBLIME7_JUCE_OK)
        if(NOT SUBLIME7_JUCE_OK EQUAL 0)
            message(FATAL_ERROR "Could not apply ${SUBLIME7_JUCE_PATCH}")
        endif()
    endif()
endif()
add_subdirectory(libs/JUCE)
if(SUBLIME7_CLAP)
    set(SUBLIME7_CJE "${CMAKE_CURRENT_SOURCE_DIR}/libs/clap-juce-extensions")
    set(SUBLIME7_CJE_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/clap-juce-extensions-surround.patch")
    execute_process(COMMAND patch -p1 -R -s -f --dry-run -i "${SUBLIME7_CJE_PATCH}" WORKING_DIRECTORY "${SUBLIME7_CJE}"
                    RESULT_VARIABLE SUBLIME7_CJE_DONE OUTPUT_QUIET ERROR_QUIET)
    if(NOT SUBLIME7_CJE_DONE EQUAL 0)
        execute_process(COMMAND patch -p1 -N -s -i "${SUBLIME7_CJE_PATCH}" WORKING_DIRECTORY "${SUBLIME7_CJE}"
                        RESULT_VARIABLE SUBLIME7_CJE_OK)
        if(NOT SUBLIME7_CJE_OK EQUAL 0)
            message(FATAL_ERROR "Could not apply ${SUBLIME7_CJE_PATCH}")
        endif()
    endif()
    add_subdirectory(libs/clap-juce-extensions EXCLUDE_FROM_ALL)
endif()

file(GLOB CONCERT7_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/concert7/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/concert7/dsp/*.cpp")
file(GLOB SUBLIME_DSP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/sublime/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vapor/*.cpp")
file(GLOB PLUGIN_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/*.cpp")
file(GLOB GUI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/*.cpp")
if(SUBLIME7_PRIVATE_SKIN)
    file(GLOB GUI_PRIVATE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/private/*.cpp")
    if(NOT GUI_PRIVATE_SOURCES)
        message(FATAL_ERROR "SUBLIME7_PRIVATE_SKIN needs the classic skin in src/gui/private (not in the repository)")
    endif()
    list(APPEND GUI_SOURCES ${GUI_PRIVATE_SOURCES})
endif()
file(GLOB FFTCONVOLVER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/FFTConvolver/*.cpp")

set(SUBLIME_GEN "${CMAKE_CURRENT_BINARY_DIR}/gen")
set(SUBLIME_FONTS
    "Regular|liberation/LiberationSans-Regular" "Bold|liberation/LiberationSans-Bold"
    "FiraRegular|fira/FiraSans-Regular" "FiraMedium|fira/FiraSans-Medium" "FiraSemiBold|fira/FiraSans-SemiBold" "Lcd|doto/Doto")
set(SUBLIME_FONT_INCS "")
foreach(pair ${SUBLIME_FONTS})
    string(REPLACE "|" ";" pl "${pair}")
    list(GET pl 0 nm)
    list(GET pl 1 src)
    add_custom_command(
        OUTPUT "${SUBLIME_GEN}/fonts_${nm}.inc"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/${src}.ttf
                -DOUTPUT=${SUBLIME_GEN}/fonts_${nm}.inc -DNAME=kFont${nm} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS resources/fonts/${src}.ttf cmake/embed.cmake
        VERBATIM)
    list(APPEND SUBLIME_FONT_INCS "${SUBLIME_GEN}/fonts_${nm}.inc")
endforeach()
add_custom_target(sublime_fonts DEPENDS ${SUBLIME_FONT_INCS})

set(SUBLIME_DEFINITIONS
    SUBLIME7_VERSION="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=1
    JUCE_LOAD_CURL_SYMBOLS_LAZILY=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
if(APPLE)
    list(APPEND SUBLIME_DEFINITIONS AUDIOFFT_APPLE_ACCELERATE)
endif()
if(SUBLIME7_PRIVATE_SKIN)
    list(APPEND SUBLIME_DEFINITIONS SUBLIME7_PRIVATE_SKIN)
endif()


function(sublime_configure_target target)
    get_target_property(own ${target} COMPILE_DEFINITIONS)
    list(FILTER own EXCLUDE REGEX "^JUCE_USE_CURL=")
    set_target_properties(${target} PROPERTIES COMPILE_DEFINITIONS "${own}")
    target_sources(${target} PRIVATE ${CONCERT7_SOURCES} ${SUBLIME_DSP_SOURCES} ${FFTCONVOLVER_SOURCES} ${GUI_SOURCES})
    add_dependencies(${target} sublime_fonts)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/concert7"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/gui"
        "${SUBLIME_GEN}")
    target_include_directories(${target} SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/libs/FFTConvolver" "${CMAKE_CURRENT_SOURCE_DIR}/libs/stb")
    target_compile_definitions(${target} PUBLIC ${SUBLIME_DEFINITIONS})
    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_audio_formats
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags)
    if(NOT CMAKE_CROSSCOMPILING)
        target_link_libraries(${target} PUBLIC juce::juce_recommended_lto_flags)
    endif()
    if(APPLE)
        target_link_libraries(${target} PRIVATE "-framework Accelerate")
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    set_source_files_properties(${FFTCONVOLVER_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/gui/Gfx.cpp" PROPERTIES COMPILE_OPTIONS "-w")
endfunction()

if(CMAKE_CROSSCOMPILING)
    set(SUBLIME7_VST3_MANIFEST FALSE)
else()
    set(SUBLIME7_VST3_MANIFEST TRUE)
endif()
set(plugin_formats VST3)
if(APPLE)
    list(APPEND plugin_formats AU)
endif()

juce_add_plugin(Sublime7
    COMPANY_NAME "chmaha"
    COMPANY_WEBSITE "https://github.com/chmaha"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${SUBLIME7_COPY_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Chmh
    PLUGIN_CODE ${SUBLIME7_CODE}
    FORMATS ${plugin_formats}
    PRODUCT_NAME "${SUBLIME7_NAME}"
    BUNDLE_ID "${SUBLIME7_ID}"
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Reverb
    VST3_AUTO_MANIFEST ${SUBLIME7_VST3_MANIFEST})
sublime_configure_target(Sublime7)
target_sources(Sublime7 PRIVATE ${PLUGIN_SOURCES})
if(APPLE AND CMAKE_CROSSCOMPILING)
    target_sources(Sublime7 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/MacAvailability.c")
endif()
target_include_directories(Sublime7 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin")
target_link_libraries(Sublime7 PRIVATE juce::juce_gui_basics juce::juce_gui_extra)
if(SUBLIME7_CLAP)
    clap_juce_extensions_plugin(TARGET Sublime7
        CLAP_ID "${SUBLIME7_ID}"
        CLAP_FEATURES audio-effect reverb stereo)
endif()

if(NOT CMAKE_CROSSCOMPILING)
    juce_add_console_app(Sublime7Dev PRODUCT_NAME "sublime7-dev")
    sublime_configure_target(Sublime7Dev)
    target_sources(Sublime7Dev PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tools/DevMain.cpp" ${PLUGIN_SOURCES})
    target_include_directories(Sublime7Dev PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin")
    target_link_libraries(Sublime7Dev PRIVATE juce::juce_gui_basics juce::juce_gui_extra)
    target_compile_definitions(Sublime7Dev PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 SUBLIME7_DEVTOOL=1 JUCE_PLUGINHOST_VST3=1
        JucePlugin_Build_Standalone=0 JucePlugin_VersionString="dev")

endif()
