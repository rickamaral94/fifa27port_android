#!/usr/bin/env bash
# Verifica a assinatura criptográfica e exige o único certificado fixo do projeto.
set -euo pipefail
if [[ $# != 2 ]]; then
  echo "uso: $0 /caminho/apksigner /caminho/app.apk" >&2
  exit 2
fi
expected=291fa87add535fea4cdb43a66aaa00f6825ec724b21c61e729fc569829c38250
cert_output=$(LC_ALL=C "$1" verify --print-certs "$2")
mapfile -t signers < <(printf '%s\n' "$cert_output" |
  sed -nE 's/^Signer #[0-9]+ certificate SHA-256 digest: ([a-fA-F0-9]{64})$/\1/p')
if [[ ${#signers[@]} -ne 1 || ${signers[0],,} != "$expected" ]]; then
  echo "APK recusado: esperado um único certificado fixo do FC 27 Amaral ($expected)." >&2
  printf '%s\n' "$cert_output" | grep -E '^Signer #[0-9]+ certificate SHA-256 digest:' >&2 || true
  exit 1
fi
printf 'Certificado fixo confirmado: %s\n' "$expected"
