# Build the pure C11 Roman core and attach it to a target.
function(roman_attach target)
  set(roman "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  option(ROMAN_LITE "Build lightweight MCU profile (<=20 KB .text, zero f64)" OFF)
  option(ROMAN_ENABLE_NEON "Use NEON/SIMD row kernels (legacy alias for ROMAN_ENABLE_SIMD)" ON)
  option(ROMAN_ENABLE_SIMD "Use platform SIMD row kernels (ARM NEON / x86 SSE2)" ON)

  set(roman_sources
    "${roman}/src/composite/argb.c"
    "${roman}/src/composite/format.c"
    "${roman}/src/geometry/line.c"
    "${roman}/src/scene/tiles.c"
    "${roman}/src/raster/coverage.c"
  )
  if(NOT ROMAN_LITE)
    list(APPEND roman_sources
      "${roman}/src/composite/modes.c"
      "${roman}/src/composite/blend.c"
      "${roman}/src/composite/filter.c"
      "${roman}/src/composite/matrix.c"
      "${roman}/src/geometry/path.c"
      "${roman}/src/geometry/stroke.c"
      "${roman}/src/paint/image.c"
      "${roman}/src/paint/ink.c"
      "${roman}/src/paint/pattern.c"
      "${roman}/src/paint/project.c"
      "${roman}/src/raster/path.c"
      "${roman}/src/scene/canvas.c"
      "${roman}/src/scene/scene.c"
    )
  endif()
  list(APPEND roman_sources "${roman}/src/roman.c")

  add_library(roman_core OBJECT ${roman_sources})
  set_target_properties(roman_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  if(NOT ESP_PLATFORM)
    set_target_properties(roman_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
  target_include_directories(roman_core PRIVATE "${roman}/include" "${roman}/src")
  if(ROMAN_LITE)
    target_compile_definitions(roman_core PRIVATE ROMAN_LITE=1)
  endif()
  if(NOT ROMAN_ENABLE_NEON OR NOT ROMAN_ENABLE_SIMD)
    target_compile_definitions(roman_core PRIVATE ROMAN_FORCE_SCALAR=1)
  endif()
  target_compile_options(roman_core PRIVATE
    $<$<C_COMPILER_ID:Clang,AppleClang,GNU>:-fno-math-errno>
    $<$<C_COMPILER_ID:GNU>:-fno-semantic-interposition>)
  target_sources(${target} PRIVATE $<TARGET_OBJECTS:roman_core>)
  target_include_directories(${target} PRIVATE "${roman}/include")
endfunction()
