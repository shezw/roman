# Build the CX core with a host compiler and the target C toolchain.
function(roman_attach target)
  set(roman "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  get_filename_component(cx "${roman}/../.." ABSOLUTE)
  set(ROMAN_CXC "${cx}/cxc/build/cxc2" CACHE FILEPATH "Host CX compiler")
  set(ROMAN_RUNTIME "${cx}/cxc0/runtime" CACHE PATH "CX runtime headers")
  if(NOT EXISTS "${ROMAN_CXC}" OR NOT EXISTS "${ROMAN_RUNTIME}/cx_runtime.h")
    message(FATAL_ERROR "Roman requires ROMAN_CXC and ROMAN_RUNTIME")
  endif()
  set(output "${CMAKE_CURRENT_BINARY_DIR}/roman-generated.inc")
  file(GLOB_RECURSE roman_modules CONFIGURE_DEPENDS "${roman}/src/*.cx")
  add_custom_command(OUTPUT "${output}"
    COMMAND "${ROMAN_CXC}" emit-c "${roman}/src/roman.cx" --root "${roman}/src"
            --no-heap --freestanding --shared --no-type-table -o "${output}"
    DEPENDS "${ROMAN_CXC}" ${roman_modules} VERBATIM)
  add_library(roman_core OBJECT "${roman}/c/roman.c" "${output}")
  set_target_properties(roman_core PROPERTIES C_STANDARD 11)
  if(NOT ESP_PLATFORM)
    set_target_properties(roman_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
  target_include_directories(roman_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ROMAN_RUNTIME}")
  target_compile_definitions(roman_core PRIVATE CX_FREESTANDING)
  option(ROMAN_ENABLE_NEON "Use NEON row kernels on little-endian AArch64" ON)
  if(NOT ROMAN_ENABLE_NEON)
    target_compile_definitions(roman_core PRIVATE ROMAN_FORCE_SCALAR=1)
  endif()
  target_compile_options(roman_core PRIVATE
    $<$<C_COMPILER_ID:Clang,AppleClang,GNU>:-fno-math-errno>
    $<$<C_COMPILER_ID:GNU>:-fno-semantic-interposition>
    $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-parentheses-equality>)
  target_sources(${target} PRIVATE $<TARGET_OBJECTS:roman_core>)
  target_include_directories(${target} PRIVATE "${roman}/c")
endfunction()
