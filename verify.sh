#!/usr/bin/env bash
# Roman · CX Language
# libs/roman/verify.sh    2026-12-28
#
# @link    : https://shezw.com
# @author  : shezw
# @email   : hello@shezw.com

set -euo pipefail
lib=$(cd "$(dirname "$0")" && pwd)
if [[ -x "$lib/../../cxc/build/cxc3" ]]; then
    cxc=${CXC:-"$lib/../../cxc/build/cxc3"}
    runtime=${ROMAN_RUNTIME:-"$lib/../../cxc0/runtime"}
elif [[ -x "$lib/../../cxc/build/cxc2" ]]; then
    cxc=${CXC:-"$lib/../../cxc/build/cxc2"}
    runtime=${ROMAN_RUNTIME:-"$lib/../../cxc0/runtime"}
else
    cxc=${CXC:-cxc}
    runtime=${ROMAN_RUNTIME:-"$(dirname "$(command -v "$cxc")")/../runtime"}
fi
if ! command -v "$cxc" >/dev/null || [[ ! -f "$runtime/cx_runtime.h" ]]; then
    echo "Set CXC to the CX compiler and ROMAN_RUNTIME to its runtime headers" >&2
    exit 1
fi
out=${1:-"$lib/build"}
mkdir -p "$out"

"$cxc" check "$lib"
"$cxc" test "$lib" --release
for entry in "$lib"/{examples,tests}/*.cx; do
    "$cxc" check "$entry" --root "$lib/src" --no-heap
done

host_cc=$(command -v clang)
san='clang -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer'
CX_CC="$san" "$cxc" test "$lib"
draw=(run "$lib/examples/aqueduct.cx" --root "$lib/src" --no-heap -Wno-parentheses-equality)
"$cxc" "${draw[@]}" --release > "$out/aqueduct.ppm"
CX_CC="$san" "$cxc" "${draw[@]}" > "$out/checked.ppm"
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

# Single translation unit, retain exported helpers. No example or test code.
"$cxc" emit-c "$lib/src/roman.cx" --root "$lib/src" --no-heap --freestanding \
    --shared --no-type-table -o "$out/roman.c"
clang --target=armv7em-none-eabihf -mcpu=cortex-m4 -std=c11 -Oz -fstack-usage \
    -DCX_FREESTANDING -DCX_NO_BOUNDS_CHECK -ffreestanding -fno-math-errno -fno-stack-protector \
    -Wno-parentheses-equality -I"$runtime" -c "$out/roman.c" -o "$out/roman.o"
if command -v xcrun >/dev/null; then
    PATH="$(dirname "$(xcrun --find llvm-size)"):$PATH"
fi
llvm-size -A "$out/roman.o"
llvm-nm -u "$out/roman.o"
grep -E ':(Cx_Roman__rect|Cx_Roman__fill|Cx_RomanArcs__draw|Cx_RomanBand__blend|roman_raster|roman_span)[[:space:]]' "$out/roman.su"

cp "$out/roman.c" "$out/roman-generated.inc"
"$host_cc" -std=c11 -O2 -DCX_FREESTANDING -I"$out" -I"$runtime" -Wno-parentheses-equality \
    -fsanitize=address,undefined -fno-sanitize-recover=all "$lib/tests/platform.c" -o "$out/platform"
"$out/platform"

# Verify x86-64 SSE2/SSSE3 parity on macOS (Rosetta) or x86_64 hosts.
if [[ "$(uname -s)" == "Darwin" ]] && arch -x86_64 /usr/bin/true 2>/dev/null; then
    "$host_cc" -arch x86_64 -msse2 -mssse3 -std=c11 -O2 -DCX_FREESTANDING -I"$out" -I"$runtime" \
        -Wno-parentheses-equality "$lib/tests/platform.c" -o "$out/platform_ssse3"
    "$out/platform_ssse3"
    "$host_cc" -arch x86_64 -msse2 -mno-ssse3 -std=c11 -O2 -DCX_FREESTANDING -I"$out" -I"$runtime" \
        -Wno-parentheses-equality "$lib/tests/platform.c" -o "$out/platform_sse2"
    "$out/platform_sse2"
fi

# Verify standalone single-file C11 amalgamation (zero CX toolchain headers) and ROMAN_LITE MCU budget.
CXC="$cxc" bash "$lib/scripts/dist.sh" "$lib/dist"
"$host_cc" -std=c11 -O2 -Wall -Wextra -Werror -I"$lib/dist" \
    "$lib/examples/c_quickstart.c" "$lib/dist/roman_amalgamation.c" -lm -o "$out/c_quickstart"
"$out/c_quickstart" "$out/quickstart_dbg.ppm"
"$host_cc" -std=c11 -O3 -DNDEBUG -Wall -Wextra -Werror -I"$lib/dist" \
    "$lib/examples/c_quickstart.c" "$lib/dist/roman_amalgamation.c" -lm -o "$out/c_quickstart_rel"
"$out/c_quickstart_rel" "$out/quickstart_rel.ppm"
cmp "$out/quickstart_dbg.ppm" "$out/quickstart_rel.ppm"

clang --target=armv7em-none-eabihf -mcpu=cortex-m4 -std=c11 -Oz -DNDEBUG -fstack-usage \
    -ffreestanding -fno-math-errno -fno-stack-protector -I"$lib/dist" \
    -c "$lib/dist/roman_amalgamation.c" -o "$out/roman_full_amalg.o"
grep -E ':(roman_raster|roman_raster_ramp|raster_dispatch|raster_with_ramp|raster_fill_fast|raster_stroke_fast|raster_multi_op_fast|raster_nested_clip_fast)[[:space:]]' "$out/roman_full_amalg.su"

clang --target=armv7em-none-eabihf -mcpu=cortex-m4 -std=c11 -Oz -Wall -Wextra -Werror \
    -ffreestanding -fno-math-errno -fno-stack-protector -I"$lib/dist" \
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
