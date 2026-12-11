#!/bin/sh
# Gera os módulos de teste do runtime (guest0.nso … guest3.nso, um por variante de guest.c) com um compilador aarch64: o GCC cruzado
# (aarch64-linux-gnu-gcc) ou o clang do NDK (CC="clang --target=aarch64-linux-android33"). Sem libc, -fPIE, linkado com link.ld.
# Uso: build.sh <pasta de saída> [compilador]
set -e
OUT=${1:?uso: build.sh <pasta de saída> [compilador]}
HERE=$(cd "$(dirname "$0")" && pwd)
CC=${2:-${CC:-aarch64-linux-gnu-gcc}}
mkdir -p "$OUT"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
FLAGS="-O2 -fPIE -ffreestanding -fno-stack-protector -fno-builtin -nostdlib -fno-asynchronous-unwind-tables -mgeneral-regs-only -mno-outline-atomics"
$CC $FLAGS -c "$HERE/crt0.S" -o "$TMP/crt0.o"
for v in 0 1 2 3; do
  $CC $FLAGS -DVARIANT=$v -c "$HERE/guest.c" -o "$TMP/guest$v.o"
  $CC $FLAGS -pie -Wl,-T,"$HERE/link.ld" -Wl,--build-id=sha1 -Wl,-z,max-page-size=0x1000 -Wl,--no-dynamic-linker -Wl,-z,norelro \
      -Wl,--hash-style=sysv -Wl,-Bsymbolic -o "$TMP/guest$v.elf" "$TMP/crt0.o" "$TMP/guest$v.o"
  python3 "$HERE/../../tools/elf2nso.py" "$TMP/guest$v.elf" "$OUT/guest$v.nso" main
done
