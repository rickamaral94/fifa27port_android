#!/usr/bin/env bash
# Testes da parte nativa, sem nenhum arquivo do jogo (pacotes sintéticos com chaves aleatórias):
#   1. host (gcc/clang do sistema): nximport_tests e fc27_tests
#   2. ARM64 (NDK, binários estáticos) sob qemu-aarch64 -cpu max: fc27_tests de novo, e o runtime:
#      - o programa de teste (native/guesttest) pelas 4 variantes: ExitProcess, serviço ausente, svc ausente, falha de memória
#      - a variante 0 com os sites desviados por trap (todos e metade)
#      - ponta a ponta: NSP sintético com o programa de teste como main → fc27 prepare → fc27 run
# Uso: scripts/test_native.sh [--sanitize]     (precisa de cmake, ninja, ANDROID_HOME com o NDK 28.2.13676358 e qemu-aarch64-static)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${FC27_OUT:-$ROOT/build/test}
SAN=OFF; [ "${1:-}" = "--sanitize" ] && SAN=ON
NDK=${ANDROID_NDK_HOME:-${ANDROID_HOME:-/opt/android-sdk}/ndk/28.2.13676358}
QEMU=${QEMU:-qemu-aarch64-static}
[ -f "$ROOT/third_party/mbedtls/library/aes.c" ] || git -C "$ROOT" submodule update --init --depth 1 third_party/mbedtls
mkdir -p "$OUT"
fail=0
ok() { echo "  ok    $1"; }
bad() { echo "  FALHA $1"; fail=1; }

echo "== host"
cmake -S "$ROOT/native" -B "$OUT/host" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DNXIMPORT_TOOLS=ON -DFC27_SANITIZE=$SAN > "$OUT/host-cmake.log"
ninja -C "$OUT/host" > "$OUT/host-build.log" || { tail -40 "$OUT/host-build.log"; exit 1; }
"$OUT/host/nximport/nximport_tests" 2> "$OUT/nximport_tests.log" && ok "nximport_tests ($(tail -1 "$OUT/nximport_tests.log"))" || { bad "nximport_tests"; grep -E "FAIL|failed" "$OUT/nximport_tests.log" | head; }
"$OUT/host/tests/fc27_tests" 2> "$OUT/fc27_tests.log" && ok "fc27_tests ($(tail -1 "$OUT/fc27_tests.log"))" || { bad "fc27_tests"; grep -E "FAIL|failed" "$OUT/fc27_tests.log" | head; }

echo "== ARM64 (NDK, qemu)"
cmake -S "$ROOT/native" -B "$OUT/arm64" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a \
      -DANDROID_PLATFORM=android-33 -DCMAKE_BUILD_TYPE=RelWithDebInfo > "$OUT/arm64-cmake.log"
ninja -C "$OUT/arm64" > "$OUT/arm64-build.log" || { tail -40 "$OUT/arm64-build.log"; exit 1; }
FC27="$QEMU -cpu max $OUT/arm64/fc27"
$QEMU -cpu max "$OUT/arm64/tests/fc27_tests" 2> "$OUT/fc27_tests-arm64.log" && ok "fc27_tests no ARM64 ($(tail -1 "$OUT/fc27_tests-arm64.log"))" || bad "fc27_tests no ARM64"

GCC=$(command -v aarch64-linux-gnu-gcc || true)
CC=${GCC:-"$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang --target=aarch64-linux-android33"}
G="$OUT/guest"; rm -rf "$G"
sh "$ROOT/native/guesttest/build.sh" "$G" "$CC" > /dev/null
run_case() {   # nome, pasta, status esperado, texto esperado na saída
  local name=$1 dir=$2 want=$3 text=$4 st=0
  $FC27 run "$dir" --timeout 60000 --log "$dir.log" > "$dir.out" 2>&1 || st=$?
  if [ "$st" = "$want" ] && grep -q -- "$text" "$dir.out" "$dir.log"; then ok "$name"; else bad "$name (saída $st, esperado $want com \"$text\")"; tail -15 "$dir.out"; fi
}
for v in 0 1 2 3; do $FC27 install-test "$G/i$v" "$G/guest$v.nso" > "$G/i$v.recomp"; done
run_case "runtime: threads, mutex, condvar, endereços, eventos, sm: TIPC/CMIF, ExitProcess" "$G/i0" 0 "FC27-GUEST ok"
run_case "runtime: serviço ausente vira o primeiro ausente" "$G/i1" 1 "primeiro ausente: serviço fsp-srv"
run_case "runtime: svc ausente vira o primeiro ausente" "$G/i2" 1 "primeiro ausente: svc 0x7f"
run_case "runtime: falha de memória com módulo+offset" "$G/i3" 3 "onde: main+0x"
for t in 1 2; do
  $FC27 install-test "$G/t$t" "$G/guest0.nso" --traps $t > "$G/t$t.recomp"
  run_case "runtime: sites por trap (modo $t)" "$G/t$t" 0 "FC27-GUEST ok"
done
for v in 0 1; do
  E="$G/e2e$v"; mkdir -p "$E/inst"
  $QEMU -cpu max "$OUT/arm64/tests/fc27_tests" --make-package "$G/guest$v.nso" "$E" > /dev/null
  if $FC27 prepare --keys "$E/prod.keys" --base "$E/base.nsp" --update "$E/update.nsp" --root "$E/inst" > "$E/prepare.out" 2>&1; then
    want=0; text="FC27-GUEST ok"; [ $v = 1 ] && { want=1; text="serviço fsp-srv"; }
    run_case "ponta a ponta $v: NSP sintético → prepare → run" "$E/inst/current" $want "$text"
  else bad "ponta a ponta $v: prepare"; tail -5 "$E/prepare.out"; fi
done
[ $fail = 0 ] && echo "TUDO OK" || { echo "HOUVE FALHAS (logs em $OUT)"; exit 1; }
