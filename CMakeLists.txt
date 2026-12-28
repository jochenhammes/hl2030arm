# Modified for hl2030arm, 2026-12-28: the preview tool and the PAPPL printer
# application were removed; the CUPS filter is the driver.
cmake_minimum_required(VERSION 3.20)
# Set this before project() so compiler checks and every target use it.
if(CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum supported macOS" FORCE)
endif()
# Bump this when shipping a user-visible driver change. The git sha is
# appended automatically so an install can be matched to a exact build.
project(sisterhl2030 VERSION 2.2.0 LANGUAGES CXX)

set(SISTER_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
add_custom_target(sister_version
  COMMAND ${CMAKE_COMMAND}
    -DSISTER_VERSION=${PROJECT_VERSION}
    -DSISTER_SOURCE_DIR=${CMAKE_SOURCE_DIR}
    -DSISTER_OUTPUT=${SISTER_GENERATED_DIR}/version.h
    -P ${CMAKE_SOURCE_DIR}/cmake/write_version.cmake
  BYPRODUCTS "${SISTER_GENERATED_DIR}/version.h"
  COMMENT "Checking driver version"
)
# So the first compile after a fresh configure does not race the header.
execute_process(
  COMMAND ${CMAKE_COMMAND}
    -DSISTER_VERSION=${PROJECT_VERSION}
    -DSISTER_SOURCE_DIR=${CMAKE_SOURCE_DIR}
    -DSISTER_OUTPUT=${SISTER_GENERATED_DIR}/version.h
    -P ${CMAKE_SOURCE_DIR}/cmake/write_version.cmake)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(APPLE)
  add_compile_options(-Werror=unguarded-availability-new)
endif()

# Build for the architecture cmake itself is running as.
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}" CACHE STRING
      "macOS architectures" FORCE)
endif()

# Smallest shipping code. CMake's Release default is -O3 (speed, larger
# __text). Atkinson's extra RAM during a job is transient and fine.
string(REPLACE "-O3" "-Os" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}" CACHE STRING
    "Flags used by the CXX compiler during RELEASE builds." FORCE)

function(sister_compile_small tgt)
  target_compile_options(${tgt} PRIVATE
    $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:-fno-exceptions;-fno-rtti>)
endfunction()

function(sister_strip tgt)
  if(NOT CMAKE_STRIP)
    return()
  endif()
  add_custom_command(TARGET ${tgt} POST_BUILD
    COMMAND ${CMAKE_STRIP} "$<TARGET_FILE:${tgt}>"
    COMMENT "Stripping ${tgt}")
endfunction()

add_library(sisterhl2030_encoder STATIC
  src/encoder/job.cc
  src/encoder/line.cc
  src/encoder/halftone.cc
  src/encoder/sister_encoder.cc
)
target_include_directories(sisterhl2030_encoder PUBLIC src)
target_compile_options(sisterhl2030_encoder PRIVATE
  $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:-Wall;-Wextra;-Wpedantic>
)
sister_compile_small(sisterhl2030_encoder)

# The halftone screen is no longer a build option: all are compiled in, and
# the filter picks one per job from the print-style setting (see kScreens in
# src/encoder/halftone.h). Drop the old cache entry so an existing
# build tree says so once instead of silently ignoring it.
if(DEFINED CACHE{SISTER_HALFTONE_SCREEN})
  message(WARNING
    "SISTER_HALFTONE_SCREEN is gone: one build prints both styles, chosen per "
    "job by print-style (pencil or newspaper). Removing it from the cache.")
  unset(SISTER_HALFTONE_SCREEN CACHE)
endif()

add_executable(sister-rawtobr src/tools/rawtobr.cpp)
target_link_libraries(sister-rawtobr PRIVATE sisterhl2030_encoder)
sister_compile_small(sister-rawtobr)
sister_strip(sister-rawtobr)

add_library(sisterhl2030_status src/status/pjl.cc)
target_include_directories(sisterhl2030_status PUBLIC src)
target_compile_options(sisterhl2030_status PRIVATE
  $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:-Wall;-Wextra;-Wpedantic>
)
sister_compile_small(sisterhl2030_status)

if(APPLE)
  add_executable(sister-status
    src/tools/sister_status.cpp
    src/status/usb_printer.cc
    ${SISTER_GENERATED_DIR}/version.h
  )
  target_include_directories(sister-status PRIVATE src ${SISTER_GENERATED_DIR})
  target_link_libraries(sister-status PRIVATE sisterhl2030_status
    "-framework IOKit" "-framework CoreFoundation")
  target_compile_options(sister-status PRIVATE
    $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:-Wall;-Wextra;-Wpedantic>
  )
  sister_compile_small(sister-status)
  add_dependencies(sister-status sister_version)
  sister_strip(sister-status)
endif()

# The driver: the CUPS filter that ppd/brother-hl2030.ppd names, against the
# CUPS that macOS ships.
if(APPLE)
  add_executable(rastertosisterhl2030 src/cups/rastertosisterhl2030.cpp)
  target_link_libraries(rastertosisterhl2030 PRIVATE sisterhl2030_encoder
    sisterhl2030_status cups cupsimage)
  target_compile_options(rastertosisterhl2030 PRIVATE -Wall -Wextra)
  sister_compile_small(rastertosisterhl2030)
  sister_strip(rastertosisterhl2030)
endif()

add_executable(test_encoder tests/test_encoder.cpp)
target_link_libraries(test_encoder PRIVATE sisterhl2030_encoder)

add_executable(test_status tests/test_status.cpp)
target_link_libraries(test_status PRIVATE sisterhl2030_status)

enable_testing()
add_test(NAME encoder COMMAND test_encoder)
add_test(NAME status COMMAND test_status)
add_test(NAME tool_regressions
  COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_tools.py $<TARGET_FILE:sister-rawtobr>)
if(APPLE)
  add_test(NAME version_freshness
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_version.py ${CMAKE_COMMAND})
  set_tests_properties(version_freshness PROPERTIES TIMEOUT 90)
endif()
if(APPLE)
  add_executable(test_ppd tests/test_ppd.cpp)
  target_link_libraries(test_ppd PRIVATE sisterhl2030_encoder)
  add_test(NAME ppd
    COMMAND test_ppd ${CMAKE_SOURCE_DIR}/ppd/brother-hl2030.ppd)
  add_test(NAME filter
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_filter.py
            $<TARGET_FILE:rastertosisterhl2030>)
  set_tests_properties(filter PROPERTIES TIMEOUT 600)
endif()

# What an install consists of: the filter, the status CLI and the PPD.
set(SISTER_INSTALL_DIR "/Library/Printers/SisterHL2030")
if(APPLE)
  install(TARGETS rastertosisterhl2030 sister-status
    RUNTIME DESTINATION ${SISTER_INSTALL_DIR})
  install(FILES ppd/brother-hl2030.ppd
    DESTINATION /Library/Printers/PPDs/Contents/Resources
    RENAME brother-hl2030-hl2030arm.ppd)
endif()
