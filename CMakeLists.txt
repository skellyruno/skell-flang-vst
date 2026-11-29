cmake_minimum_required(VERSION 3.22)
project(SkellFlang VERSION 0.9.2 LANGUAGES C CXX)
include(FetchContent)
if(DEFINED JUCE_PATH AND EXISTS "${JUCE_PATH}/CMakeLists.txt")
  add_subdirectory("${JUCE_PATH}" JUCE)
else()
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()
add_subdirectory(SkellCore)
juce_add_plugin(SkellFlang
  COMPANY_NAME "Skell Audio"
  BUNDLE_ID "audio.skell.skellflang"
  PLUGIN_MANUFACTURER_CODE SkAu
  PLUGIN_CODE Fl26
  FORMATS VST3
  PRODUCT_NAME "Skell-Flang"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)
juce_generate_juce_header(SkellFlang)
target_sources(SkellFlang PRIVATE Source/PluginProcessor.cpp Source/PluginProcessor.h Source/PluginEditor.cpp Source/PluginEditor.h Source/FlangDSP.h)
target_compile_features(SkellFlang PRIVATE cxx_std_17)
target_compile_definitions(SkellFlang PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0)
target_compile_definitions(SkellFlang PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(SkellFlang PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_extra juce::juce_dsp)

target_link_libraries(SkellFlang PRIVATE SkellCore::DSP SkellCore::UI)

# CI-only editor/render smoke target. Not a standalone audio plugin; the
# distribution artifact includes VST3 only.
option(SKELLFLANG_BUILD_UI_SMOKE "Build the JUCE editor smoke-test program" OFF)
# Reuse the plugin's compiled JUCE modules rather than compiling a second
# standalone application with conflicting JUCE_STANDALONE_APPLICATION flags.
function(skellflang_host_test name)
  add_executable(${name} ${ARGN})
  target_compile_features(${name} PRIVATE cxx_std_17)
  target_include_directories(${name} PRIVATE "$<TARGET_PROPERTY:SkellFlang,INCLUDE_DIRECTORIES>" "${CMAKE_CURRENT_SOURCE_DIR}/Source")
  target_compile_definitions(${name} PRIVATE "$<TARGET_PROPERTY:SkellFlang,COMPILE_DEFINITIONS>")
  target_link_libraries(${name} PRIVATE SkellFlang)
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${name}_artefacts/$<CONFIG>")
endfunction()
if(SKELLFLANG_BUILD_UI_SMOKE)
  skellflang_host_test(SkellFlangUiSmoke tests/test_ui_host.cpp)
  skellflang_host_test(SkellFlangMultiBench tests/bench_multi_instance.cpp tests/allocation_probe.cpp)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    skellflang_host_test(SkellFlangHeapAudit tests/test_host_heap.cpp tests/heap_probe.cpp)
    target_compile_options(SkellFlangHeapAudit PRIVATE -fno-builtin)
  endif()
endif()


# One normal VST3 build. Native source is mandatory; no fallback algorithm.
set(SKELLY_FLANGUS_SOURCE_DIR "" CACHE PATH "Native Flangus source override (optional)")
if(SKELLY_FLANGUS_SOURCE_DIR STREQUAL "" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Source/NativeFlangus/Flangus.cpp")
  set(SKELLY_FLANGUS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Source/NativeFlangus")
endif()
if(SKELLY_FLANGUS_SOURCE_DIR STREQUAL "")
  message(FATAL_ERROR "Native Flangus is mandatory: install the licensed source in Source/NativeFlangus")
endif()
if(NOT SKELLY_FLANGUS_SOURCE_DIR STREQUAL "")
  foreach(f Flangus.cpp SkellFlangusAdapter.h core/FlangusFastDist.h)
    if(NOT EXISTS "${SKELLY_FLANGUS_SOURCE_DIR}/${f}")
      message(FATAL_ERROR "Missing native Flangus source: ${f}")
    endif()
  endforeach()
  # Preserve the exact original native implementation for regression tests.
  # Older external source overrides may still use that original implementation.
  set(SKELL_FLANGUS_ENGINE_CPP "${SKELLY_FLANGUS_SOURCE_DIR}/Flangus.cpp")
  if(EXISTS "${SKELLY_FLANGUS_SOURCE_DIR}/FlangusRT.cpp")
    set(SKELL_FLANGUS_ENGINE_CPP "${SKELLY_FLANGUS_SOURCE_DIR}/FlangusRT.cpp")
  endif()
  target_sources(SkellFlang PRIVATE "${SKELL_FLANGUS_ENGINE_CPP}" Source/SkellRawFlangusPath.h)
  target_include_directories(SkellFlang PUBLIC "${SKELLY_FLANGUS_SOURCE_DIR}")
  target_compile_definitions(SkellFlang PUBLIC SKELLFLANG_RAW_ENGINE=1)
endif()

option(SKELLY_FLANGUS_SAMPLE_CLOCK_RAMP "Use sample-clock native gain slew" OFF)
if(SKELLY_FLANGUS_SAMPLE_CLOCK_RAMP)
  if(SKELLY_FLANGUS_SOURCE_DIR STREQUAL "")
    message(FATAL_ERROR "Sample-clock ramp requires native v2 DSP source")
  endif()
  target_compile_definitions(SkellFlang PUBLIC SKELLFLANG_SAMPLE_CLOCK_RAMP=1)
endif()

# Vendored owner-authorized native Classic Chorus; no external DSP dependency.
set(SKELL_CHORUS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Source/NativeChorus" CACHE PATH "Vendored Classic Chorus source directory")
foreach(f ChorusFx.cpp core/ChorusFx.h core/Simd.h)
  if(NOT EXISTS "${SKELL_CHORUS_SOURCE_DIR}/${f}")
    message(FATAL_ERROR "Classic Chorus source required: ${f}")
  endif()
endforeach()
target_sources(SkellFlang PRIVATE "${SKELL_CHORUS_SOURCE_DIR}/ChorusFx.cpp" Source/NativeClassicChorusPath.h Source/ClassicChorusSettings.h)
target_include_directories(SkellFlang PUBLIC "${SKELL_CHORUS_SOURCE_DIR}")

if(MSVC)
  set_source_files_properties("${SKELL_CHORUS_SOURCE_DIR}/ChorusFx.cpp" PROPERTIES COMPILE_OPTIONS "/fp:strict")
endif()

# Mandatory recovered Flanger, compiled into the same production VST3.
target_sources(SkellFlang PRIVATE Source/NativeFlanger/FlangerRT.cpp Source/NativeFlangerPath.h)
target_compile_definitions(SkellFlang PUBLIC SKELLFLANG_NATIVE_FLANGER=1)
if(MSVC)
  set_source_files_properties(Source/NativeFlanger/FlangerRT.cpp PROPERTIES COMPILE_OPTIONS "/fp:strict")
endif()

# Optional test-only baseline. Never compiles the previous engine into VST3.
set(SKELLFLANG_BENCH_BASELINE_SOURCE_DIR "" CACHE PATH "Checkout of the previous processor for paired benchmarking")
if(SKELLFLANG_BENCH_BASELINE_SOURCE_DIR)
  set(old_src "${CMAKE_CURRENT_BINARY_DIR}/paired-baseline/Source")
  file(COPY "${SKELLFLANG_BENCH_BASELINE_SOURCE_DIR}/Source" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/paired-baseline")
  file(READ "${old_src}/PluginProcessor.cpp" baseline)
  string(REPLACE "#include \"PluginEditor.h\"" "" baseline "${baseline}")
  string(REPLACE "return new SkellFlangAudioProcessorEditor(*this);" "return nullptr;" baseline "${baseline}")
  string(REPLACE "createPluginFilter()" "createBaselineProcessor()" baseline "${baseline}")
  file(WRITE "${old_src}/PluginProcessor.cpp" "#undef SKELLFLANG_NATIVE_FLANGER\n#define SkellFlangAudioProcessor BaselineFlangAudioProcessor\n#define skellflang baselineflang\n${baseline}")
  skellflang_host_test(SkellFlangPairedBench tests/bench_flanger_host.cpp "${old_src}/PluginProcessor.cpp")
endif()
