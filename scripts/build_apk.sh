#!/usr/bin/env bash
# Monta o APK do FC 27 Amaral (arm64-v8a) a partir deste repositório e do Peanuts Native fixado no submódulo.
#
#   scripts/build_apk.sh            → build/fc27-amaral-<versão>.apk (+ .sha256)
#
# Precisa de: ANDROID_HOME (SDK com a plataforma 36, build-tools 35, NDK 28.2.13676358 e CMake 3.22.1), JDK 17+, Python 3, zsh e o .NET 10 SDK
# (o tradutor de shaders do Peanuts é compilado com NativeAOT para o Android). Primeira vez: ~3 minutos para o stage, ~2 para o APK.
#
# Assinatura (o mesmo certificado em todas as versões instaláveis, para atualizar sem desinstalar):
#   FC27_KEYSTORE=<arquivo .p12>  FC27_KEY_ALIAS=fc27-amaral  FC27_KEYSTORE_PASS=<senha>
# Sem elas o script gera build/fc27-amaral-<versão>-NAO-ASSINADO-PELA-CHAVE-FIXA.apk (chave de debug), que serve para testar mas não atualiza
# uma instalação assinada pela chave fixa.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${FC27_OUT:-$ROOT/build}
APP_ID=io.github.rickamaral94.fc27
LABEL="FC 27 Amaral"
VERSION=$(tr -d ' \n' < "$ROOT/VERSION")
IFS=. read -r VX VY VZ <<< "$VERSION"
VERSION_CODE=$((VX * 1000000 + VY * 1000 + VZ))
: "${ANDROID_HOME:?defina ANDROID_HOME (o SDK do Android)}"
NDK=${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/28.2.13676358}
[ -d "$NDK/toolchains/llvm/prebuilt" ] || { echo "NDK 28.2.13676358 não encontrado em $NDK"; exit 1; }
export ANDROID_NDK_HOME=$NDK ANDROID_SDK_ROOT=$ANDROID_HOME
export PATH="$ANDROID_HOME/cmake/3.22.1/bin:$PATH"
if [ -n "${DOTNET_ROOT:-}" ]; then export PATH="$DOTNET_ROOT:$PATH"; fi
command -v dotnet >/dev/null || { echo "o .NET 10 SDK é necessário (dotnet no PATH ou DOTNET_ROOT)"; exit 1; }
command -v zsh >/dev/null || { echo "zsh é necessário (os scripts de stage do Peanuts são zsh)"; exit 1; }
PN="$ROOT/third_party/peanuts-native"
[ -f "$PN/android/app/build.gradle" ] || git -C "$ROOT" submodule update --init --depth 1 third_party/peanuts-native
PN_COMMIT=$(git -C "$PN" rev-parse HEAD)
FC_COMMIT=$(git -C "$ROOT" rev-parse --short=12 HEAD 2>/dev/null || echo sem-git)
mkdir -p "$OUT"

echo "== 1/5 stage do preparador no aparelho (Peanuts $PN_COMMIT)"
STAGE="$OUT/stagework/stage"
if [ "$(cat "$OUT/stagework/.peanuts-commit" 2>/dev/null)" != "$PN_COMMIT" ] || [ ! -f "$STAGE/lib/libnxpack.so" ]; then
  rm -rf "$OUT/stagework"; mkdir -p "$OUT/stagework"
  # o script de stage do Peanuts para Linux; ele compila dentro da árvore do Peanuts (obj/ do tradutor), então roda numa cópia
  rsync -a --delete --exclude .git "$PN/" "$OUT/peanuts-stage-src/"
  (export MSBuildEnableWorkloadResolver=false DOTNET_CLI_TELEMETRY_OPTOUT=1; zsh "$OUT/peanuts-stage-src/peanuts/scripts/ondevice-stage.sh" "$OUT/stagework" all) > "$OUT/stage.log" 2>&1 \
    || { tail -30 "$OUT/stage.log"; echo "o stage falhou (log: $OUT/stage.log)"; exit 1; }
  echo "$PN_COMMIT" > "$OUT/stagework/.peanuts-commit"
fi

echo "== 2/5 assets próprios (executável do autoteste ARM64, dados do build)"
ASSETS="$OUT/fc27-assets"; rm -rf "$ASSETS"; mkdir -p "$ASSETS"
sh "$ROOT/native/arm64test/build.sh" "$ASSETS/fc27selftest.nso" "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang --target=aarch64-linux-android33"
printf 'fc27_commit\t%s\npeanuts_commit\t%s\nversao\t%s (%s)\n' "$FC_COMMIT" "$PN_COMMIT" "$VERSION" "$VERSION_CODE" > "$ASSETS/fc27-build.txt"

echo "== 3/5 cópia do Peanuts com a camada do FC 27"
SRC="$OUT/peanuts-src"
rsync -a --delete --exclude .git --exclude 'android/app/build' --exclude 'android/app/.cxx' --exclude 'android/app/out' --exclude 'android/app/local.properties' "$PN/" "$SRC/"
python3 "$ROOT/tools/overlay_peanuts.py" "$SRC" "$ROOT" "$ASSETS"
echo "sdk.dir=$ANDROID_HOME" > "$SRC/android/app/local.properties"

echo "== 4/5 Gradle"
( cd "$SRC/android/app" && ./gradlew --no-daemon -q \
    -PnxApp=peanuts -PnxAppId=fc27 -Pfc27AppId=$APP_ID "-Pfc27Label=$LABEL" \
    -PnxGames=0100C49025D3E000 -PnxGenericHost=false -PnxLsfg=false \
    -PnxPackStage="$STAGE" -PnxVersion="$VERSION" -PnxVersionCode=$VERSION_CODE apk ) > "$OUT/gradle.log" 2>&1 \
  || { grep -v "^warning:\|deprecat" "$OUT/gradle.log" | tail -60; echo "o Gradle falhou (log: $OUT/gradle.log)"; exit 1; }
RAW=$(ls -t "$SRC"/android/app/out/*.apk | head -1)

echo "== 5/5 assinatura"
BT=$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)
if [ -n "${FC27_KEYSTORE:-}" ]; then
  APK="$OUT/fc27-amaral-$VERSION.apk"
  "$BT/apksigner" sign --ks "$FC27_KEYSTORE" --ks-key-alias "${FC27_KEY_ALIAS:-fc27-amaral}" --ks-pass env:FC27_KEYSTORE_PASS --key-pass env:FC27_KEYSTORE_PASS \
      --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true --out "$APK" "$RAW"
else
  APK="$OUT/fc27-amaral-$VERSION-NAO-ASSINADO-PELA-CHAVE-FIXA.apk"
  cp "$RAW" "$APK"
  echo "AVISO: sem FC27_KEYSTORE; o APK ficou com a chave de debug do Gradle e não atualiza uma instalação da chave fixa."
fi
rm -f "$APK.idsig"
"$BT/apksigner" verify --print-certs "$APK" | grep -E "SHA-256|DN" | head -3
CERT=$("$BT/apksigner" verify --print-certs "$APK" | sed -n 's/.*certificate SHA-256 digest: //p' | head -1)
(cd "$(dirname "$APK")" && sha256sum "$(basename "$APK")" > "$(basename "$APK").sha256")
unzip -l "$APK" | grep -E "lib/arm64-v8a/lib(fc27core|nxhost|nximport)|assets/fc27" | awk '{print "  " $1 "\t" $4}'
echo "APK: $APK"
echo "SHA-256 do APK: $(cut -d' ' -f1 "$APK.sha256")"
echo "certificado SHA-256: $CERT"
echo "applicationId $APP_ID, versão $VERSION ($VERSION_CODE)"
