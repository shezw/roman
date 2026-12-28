#!/usr/bin/env bash
# Roman · CX Language
# libs/roman/verify.sh    2026-12-28
#
# @link    : https://shezw.com
# @author  : shezw
# @email   : hello@shezw.com

set -euo pipefail
lib=$(cd "$(dirname "$0")" && pwd)
if [[ -x "$lib/../../cxc/build/cxc2" ]]; then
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
