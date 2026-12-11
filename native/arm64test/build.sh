#!/bin/sh
# Gera o executável de teste do autoteste ARM64 (fc27selftest.nso) com um compilador aarch64: o GCC cruzado do Linux
# (aarch64-linux-gnu-gcc) ou o clang do NDK (--target=aarch64-linux-android33). Sem libc, -fPIE, linkado com link.ld.
# Uso: build.sh <saída.nso> [compilador]
set -e
OUT=${1:?uso: build.sh <saída.nso> [compilador]}
HERE=$(cd "$(dirname "$0")" && pwd)
CC=${2:-${CC:-aarch64-linux-gnu-gcc}}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
FLAGS="-O2 -fPIE -ffreestanding -fno-stack-protector -fno-builtin -nostdlib -fno-asynchronous-unwind-tables -mgeneral-regs-only"
$CC $FLAGS -c "$HERE/crt0.S" -o "$TMP/crt0.o"
$CC $FLAGS -c "$HERE/test.c" -o "$TMP/test.o"
$CC $FLAGS -pie -Wl,-T,"$HERE/link.ld" -Wl,--build-id=sha1 -Wl,-z,max-page-size=0x1000 -Wl,--no-dynamic-linker -Wl,-z,norelro \
    -Wl,--hash-style=sysv -Wl,-Bsymbolic -o "$TMP/test.elf" "$TMP/crt0.o" "$TMP/test.o"
python3 "$HERE/../../tools/elf2nso.py" "$TMP/test.elf" "$OUT" fc27selftest
