#!/usr/bin/env bash
# Monta o APK do FC 27 Amaral (arm64-v8a) a partir só deste repositório.
#
#   scripts/build_apk.sh            → build/fc27-amaral-<versão>.apk (+ .sha256)
#
# Precisa de: ANDROID_HOME (SDK com a plataforma 35, build-tools 35, NDK 28.2.13676358 e CMake 3.22.1), JDK 17+ e Python 3.
# Gradle: o wrapper (android/gradlew, 8.14.3); FC27_GRADLE=<gradle> usa outro executável (por exemplo, um Gradle já instalado, offline).
#
# Assinatura (o mesmo certificado em todas as versões, para atualizar sem desinstalar):
#   FC27_KEYSTORE=<arquivo .p12>  FC27_KEY_ALIAS=fc27-amaral  FC27_KEYSTORE_PASS=<senha>
# Sem elas o APK sai com a chave de debug, com -NAO-ASSINADO-PELA-CHAVE-FIXA no nome: serve para testar, mas não atualiza uma instalação da
# chave fixa.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${FC27_OUT:-$ROOT/build}
if [[ "${FC27_REQUIRE_FIXED_SIGNER:-0}" == 1 && -z "${FC27_KEYSTORE:-}" ]]; then
  echo "Build de distribuição recusado: configure a chave fixa original no ambiente de build." >&2
  exit 1
fi
VERSION=$(tr -d ' \n' < "$ROOT/VERSION")
: "${ANDROID_HOME:?defina ANDROID_HOME (o SDK do Android)}"
NDK=${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/28.2.13676358}
[ -d "$NDK/toolchains/llvm/prebuilt" ] || { echo "NDK 28.2.13676358 não encontrado em $NDK"; exit 1; }
[ -f "$ROOT/third_party/mbedtls/library/aes.c" ] || git -C "$ROOT" submodule update --init --depth 1 third_party/mbedtls
FC_COMMIT=$(git -C "$ROOT" rev-parse --short=12 HEAD 2>/dev/null || echo sem-git)
mkdir -p "$OUT"

echo "== 1/3 assets (programa de teste do runtime, dados do build)"
ASSETS="$OUT/fc27-assets"; rm -rf "$ASSETS"; mkdir -p "$ASSETS"
GT="$OUT/guesttest"; rm -rf "$GT"
sh "$ROOT/native/guesttest/build.sh" "$GT" "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang --target=aarch64-linux-android33" >/dev/null
cp "$GT/guest0.nso" "$ASSETS/guest0.nso"
printf 'fc27_commit\t%s\nversao\t%s\n' "$FC_COMMIT" "$VERSION" > "$ASSETS/fc27-build.txt"
mkdir -p "$ASSETS/licenses"
cp "$ROOT/LICENSE" "$ASSETS/licenses/FC27-AMARAL-LICENSE.txt"
cp "$ROOT/NOTICE.md" "$ASSETS/licenses/NOTICE.md"
cp "$ROOT/native/nximport/LICENSE" "$ASSETS/licenses/nximport-MIT.txt"
cp "$ROOT/third_party/mbedtls/LICENSE" "$ASSETS/licenses/mbedtls-LICENSE.txt"

echo "== 2/3 Gradle (Java + libfc27.so)"
echo "sdk.dir=$ANDROID_HOME" > "$ROOT/android/local.properties"
GRADLE=${FC27_GRADLE:-$ROOT/android/gradlew}
( cd "$ROOT/android" && "$GRADLE" --no-daemon -q -Pfc27Assets="$ASSETS" :app:assembleRelease ) > "$OUT/gradle.log" 2>&1 \
  || { grep -v "^warning:\|deprecat\|JAVA_TOOL_OPTIONS\|_JAVA_OPTIONS" "$OUT/gradle.log" | tail -60; echo "o Gradle falhou (log: $OUT/gradle.log)"; exit 1; }
RAW="$ROOT/android/app/build/outputs/apk/release/app-release.apk"

echo "== 3/3 conferência"
BT=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
if [ -n "${FC27_KEYSTORE:-}" ]; then
  APK="$OUT/fc27-amaral-$VERSION.apk"
  "$ROOT/scripts/verify_apk_signer.sh" "$BT/apksigner" "$RAW"
else
  APK="$OUT/fc27-amaral-$VERSION-NAO-ASSINADO-PELA-CHAVE-FIXA.apk"
  "$BT/apksigner" verify --print-certs "$RAW"
  echo "AVISO: assinatura de debug. Este APK serve só para testes."
fi
"$BT/zipalign" -c -P 16 4 "$RAW"
echo "  alinhamento de 16 KB: ok"
cp "$RAW" "$APK"
(cd "$(dirname "$APK")" && sha256sum "$(basename "$APK")" > "$(basename "$APK").sha256")
unzip -l "$APK" | grep -E "lib/arm64-v8a/|assets/" | awk '{print "  " $1 "\t" $4}'
echo "APK: $APK"
cat "$APK.sha256"
