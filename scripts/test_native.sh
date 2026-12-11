#!/bin/sh
# Testes do núcleo fc27core com pacotes sintéticos (nenhum arquivo do jogo, nenhuma chave real).
#   scripts/test_native.sh host    -> testes no PC (x86_64) com AddressSanitizer + UBSan
#   scripts/test_native.sh arm64   -> testes ARM64 (NDK, bionic estático) sob qemu-aarch64-static, incluindo o
#                                     autoteste do carregador com o executável próprio (NSO do clang do NDK e,
#                                     se houver aarch64-linux-gnu-gcc, também o do GCC)
#   scripts/test_native.sh         -> os dois
# Variáveis: ANDROID_HOME (padrão /opt/android-sdk), NDK (padrão: o NDK mais novo em $ANDROID_HOME/ndk), QEMU.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/build/tests
WHAT=${1:-all}
mkdir -p "$OUT"

host() {
  echo "== host (ASan + UBSan)"
  cmake -S "$ROOT/native/fc27core" -B "$OUT/host" -DCMAKE_BUILD_TYPE=Debug -DFC27_SANITIZE=ON -DCMAKE_C_COMPILER=${CC:-cc} >/dev/null
  cmake --build "$OUT/host" -j"$(nproc)" >/dev/null
  rm -rf "$OUT/host-work"
  ASAN_OPTIONS=detect_leaks=0 "$OUT/host/fc27_tests" "$OUT/host-work"
}

arm64() {
  ANDROID_HOME=${ANDROID_HOME:-/opt/android-sdk}
  NDK=${NDK:-$(ls -d "$ANDROID_HOME"/ndk/* | sort -V | tail -1)}
  QEMU=${QEMU:-qemu-aarch64-static}
  CLANG="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang --target=aarch64-linux-android33"
  echo "== arm64 (NDK $(basename "$NDK"), $QEMU)"
  cmake -S "$ROOT/native/fc27core" -B "$OUT/arm64" -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-33 -DFC27_TESTS=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
  cmake --build "$OUT/arm64" -j"$(nproc)" >/dev/null
  sh "$ROOT/native/arm64test/build.sh" "$OUT/selftest-clang.nso" "$CLANG"
  rm -rf "$OUT/arm64-work"
  "$QEMU" -cpu max "$OUT/arm64/fc27_tests" "$OUT/arm64-work" "$OUT/selftest-clang.nso"
  if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
    sh "$ROOT/native/arm64test/build.sh" "$OUT/selftest-gcc.nso" aarch64-linux-gnu-gcc
    rm -rf "$OUT/arm64-work"
    "$QEMU" -cpu max "$OUT/arm64/fc27_tests" "$OUT/arm64-work" "$OUT/selftest-gcc.nso"
  fi
}

case "$WHAT" in
  host) host ;;
  arm64) arm64 ;;
  all) host; arm64 ;;
  *) echo "uso: $0 [host|arm64|all]" >&2; exit 2 ;;
esac
