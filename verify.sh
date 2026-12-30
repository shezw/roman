#!/usr/bin/env bash
# Roman · Pure C11 Verification Suite
# BSD 3-Clause License — see LICENSE.

set -euo pipefail
lib=$(cd "$(dirname "$0")" && pwd)
out=${1:-"$lib/build"}
mkdir -p "$out"

host_cc=${CC:-clang}
MATH_LIB=(-lm)

CORE_SRCS=(
    "$lib/src/composite/argb.c"
    "$lib/src/composite/format.c"
    "$lib/src/geometry/line.c"
    "$lib/src/scene/tiles.c"
    "$lib/src/raster/coverage.c"
    "$lib/src/composite/modes.c"
    "$lib/src/composite/blend.c"
    "$lib/src/composite/filter.c"
    "$lib/src/composite/matrix.c"
    "$lib/src/geometry/path.c"
    "$lib/src/geometry/stroke.c"
    "$lib/src/paint/image.c"
    "$lib/src/paint/ink.c"
    "$lib/src/paint/pattern.c"
    "$lib/src/paint/project.c"
    "$lib/src/raster/path.c"
    "$lib/src/scene/canvas.c"
    "$lib/src/scene/scene.c"
)
FULL_SRCS=("${CORE_SRCS[@]}" "$lib/src/roman.c")

WARN_FLAGS=(-std=c11 -Wall -Wextra -Werror -fno-math-errno)
SAN_FLAGS=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)

# 1. Core unit tests + exhaustive 16x16 reference tests (Release & ASan/UBSan).
"$host_cc" "${WARN_FLAGS[@]}" -O2 -I"$lib/include" -I"$lib/src" "${FULL_SRCS[@]}" \
    "$lib/tests/roman_test.c" "${MATH_LIB[@]}" -o "$out/roman_test_rel"
"$out/roman_test_rel"
"$host_cc" "${WARN_FLAGS[@]}" -O1 "${SAN_FLAGS[@]}" -I"$lib/include" -I"$lib/src" "${FULL_SRCS[@]}" \
    "$lib/tests/roman_test.c" "${MATH_LIB[@]}" -o "$out/roman_test_san"
"$out/roman_test_san"

"$host_cc" "${WARN_FLAGS[@]}" -O2 "${SAN_FLAGS[@]}" -I"$lib/include" -I"$lib/src" "${FULL_SRCS[@]}" \
    "$lib/tests/layers_test.c" "${MATH_LIB[@]}" -o "$out/layers_test"
"$out/layers_test"

# 2. Aqueduct reference scene (Release vs ASan/UBSan bit-for-bit + exact SHA-256).
"$host_cc" "${WARN_FLAGS[@]}" -O3 -DNDEBUG -I"$lib/include" -I"$lib/src" "${FULL_SRCS[@]}" \
    "$lib/examples/aqueduct.c" "${MATH_LIB[@]}" -o "$out/aqueduct_rel"
"$out/aqueduct_rel" > "$out/aqueduct.ppm"
"$host_cc" "${WARN_FLAGS[@]}" -O1 "${SAN_FLAGS[@]}" -I"$lib/include" -I"$lib/src" "${FULL_SRCS[@]}" \
    "$lib/examples/aqueduct.c" "${MATH_LIB[@]}" -o "$out/aqueduct_san"
"$out/aqueduct_san" > "$out/checked.ppm"
cmp "$out/aqueduct.ppm" "$out/checked.ppm"
expected=4daa106249f61f4c5e62f0b358aa20447ba05ee2d8dbf11096662490169c99dc
if command -v shasum >/dev/null; then
    actual=$(shasum -a 256 "$out/aqueduct.ppm")
else
    actual=$(sha256sum "$out/aqueduct.ppm")
fi
if [[ ${actual%% *} != "$expected" ]]; then
    echo "Unexpected image $actual" >&2
    exit 1
fi
echo "Matched image $out/aqueduct.ppm"

# 3. Card dirty-region example check.
"$host_cc" "${WARN_FLAGS[@]}" -O2 -I"$lib/include" -I"$lib/src" "${FULL_SRCS[@]}" \
    "$lib/examples/card.c" "${MATH_LIB[@]}" -o "$out/card"

# 4. Platform SIMD vs scalar parity + parallel bands + accel hooks + regressions.
"$host_cc" "${WARN_FLAGS[@]}" -O2 "${SAN_FLAGS[@]}" -I"$lib/include" -I"$lib/src" "${CORE_SRCS[@]}" \
    "$lib/tests/platform.c" "${MATH_LIB[@]}" -o "$out/platform"
"$out/platform"

"$host_cc" "${WARN_FLAGS[@]}" -O2 -DROMAN_FORCE_SCALAR=1 -I"$lib/include" -I"$lib/src" "${CORE_SRCS[@]}" \
    "$lib/tests/platform.c" "${MATH_LIB[@]}" -o "$out/platform_scalar"
"$out/platform_scalar"

# Verify x86-64 SSE2/SSSE3 parity on macOS (Rosetta) or x86_64 hosts.
if [[ "$(uname -s)" == "Darwin" ]] && arch -x86_64 /usr/bin/true 2>/dev/null; then
    "$host_cc" -arch x86_64 -msse2 -mssse3 "${WARN_FLAGS[@]}" -O2 -I"$lib/include" -I"$lib/src" \
        "${CORE_SRCS[@]}" "$lib/tests/platform.c" -o "$out/platform_ssse3"
    "$out/platform_ssse3"
    "$host_cc" -arch x86_64 -msse2 -mno-ssse3 "${WARN_FLAGS[@]}" -O2 -I"$lib/include" -I"$lib/src" \
        "${CORE_SRCS[@]}" "$lib/tests/platform.c" -o "$out/platform_sse2"
    "$out/platform_sse2"
fi

# 5. Standalone single-file C11 amalgamation & Debug vs Release parity.
bash "$lib/scripts/dist.sh" "$lib/dist"
"$host_cc" "${WARN_FLAGS[@]}" -O2 -I"$lib/dist" \
    "$lib/examples/c_quickstart.c" "$lib/dist/roman_amalgamation.c" "${MATH_LIB[@]}" -o "$out/c_quickstart"
"$out/c_quickstart" "$out/quickstart_dbg.ppm"
"$host_cc" "${WARN_FLAGS[@]}" -O3 -DNDEBUG -I"$lib/dist" \
    "$lib/examples/c_quickstart.c" "$lib/dist/roman_amalgamation.c" "${MATH_LIB[@]}" -o "$out/c_quickstart_rel"
"$out/c_quickstart_rel" "$out/quickstart_rel.ppm"
cmp "$out/quickstart_dbg.ppm" "$out/quickstart_rel.ppm"

# 6. Cortex-M4 freestanding size, stack-usage & zero-f64/libm verification.
if command -v xcrun >/dev/null; then
    PATH="$(dirname "$(xcrun --find llvm-size)"):$PATH"
fi

clang --target=armv7em-none-eabihf -mcpu=cortex-m4 -std=c11 -Oz -DNDEBUG -Wall -Wextra -Werror \
    -fstack-usage -ffreestanding -fno-math-errno -fno-stack-protector -I"$lib/dist" \
    -c "$lib/dist/roman_amalgamation.c" -o "$out/roman_full_amalg.o"
llvm-size -A "$out/roman_full_amalg.o"
grep -E ':(roman_raster|roman_raster_ramp|raster_dispatch|raster_with_ramp|raster_fill_fast|raster_stroke_fast|raster_multi_op_fast|raster_nested_clip_fast)[[:space:]]' "$out/roman_full_amalg.su"

clang --target=armv7em-none-eabihf -mcpu=cortex-m4 -std=c11 -Oz -Wall -Wextra -Werror \
    -fstack-usage -ffreestanding -fno-math-errno -fno-stack-protector -I"$lib/dist" \
    -c "$lib/dist/roman_lite_amalgamation.c" -o "$out/roman_lite.o"
llvm-size -A "$out/roman_lite.o"
lite_text=$(llvm-size -A "$out/roman_lite.o" | awk '$1==".text"{print $2}')
if [[ -z "$lite_text" || "$lite_text" -gt 20480 ]]; then
    echo "ROMAN_LITE .text budget exceeded: ${lite_text:-unknown} > 20480 B" >&2
    exit 1
fi
if llvm-nm -u "$out/roman_lite.o" | grep -qE '__aeabi_d|floor'; then
    echo "ROMAN_LITE pulled double-precision soft-float or libm symbols:" >&2
    llvm-nm -u "$out/roman_lite.o" >&2
    exit 1
fi
echo "PASS ROMAN_LITE Cortex-M4: .text=${lite_text} B (<=20480 B), zero f64/libm symbols"
