# Assinatura do APK

O Android só aceita atualizar `io.github.rickamaral94.fc27` sem desinstalar quando o APK novo tem o mesmo
certificado. Desinstalar apaga os saves. Por isso todas as versões são assinadas com uma única chave fixa.

| Item | Valor |
|---|---|
| Arquivo | `fc27-amaral.p12` (PKCS#12, RSA 4096) |
| Alias | `fc27-amaral` |
| Titular | `CN=FC 27 Amaral, O=rickamaral94` |
| Validade | até 2057 |
| SHA-256 do certificado | `29:1F:A8:7A:DD:53:5F:EA:4C:DB:43:A6:6A:AA:00:F6:82:5E:C7:24:B2:1C:61:E7:29:FC:56:98:29:C3:82:50` |

A chave e a senha **nunca** entram no git. O `.gitignore` bloqueia `private/`, `*.p12`, `*.jks`, `*.keystore` e
`keystore.properties`. Guarde as duas fora do repositório, em dois lugares. Uma chave perdida significa
desinstalar, e com isso perder os saves, para instalar a próxima versão.

## Build local

```sh
FC27_KEYSTORE=/caminho/fc27-amaral.p12 FC27_KEY_ALIAS=fc27-amaral FC27_KEYSTORE_PASS='...' \
ANDROID_HOME=~/Android/Sdk scripts/build_apk.sh
```

O Gradle lê as mesmas variáveis (`android/app/build.gradle`), então `./gradlew :app:assembleRelease` dentro de `android/`
também assina com a chave fixa.

Sem essas variáveis, o script gera `fc27-amaral-<versão>-NAO-ASSINADO-PELA-CHAVE-FIXA.apk`. Ele serve para testar,
mas não atualiza uma instalação feita com a chave fixa.

## CI (opcional)

Para a CI assinar, cadastre estes três segredos do repositório (Settings › Secrets and variables › Actions):

- `FC27_KEYSTORE_B64`: o resultado de `base64 -w0 fc27-amaral.p12`;
- `FC27_KEYSTORE_PASS`;
- `FC27_KEY_ALIAS`: `fc27-amaral`.

O workflow grava a chave em `$RUNNER_TEMP` e a apaga no fim. O artefato publicado contém só o APK e o `.sha256`.

## Conferir um APK

Para distribuição, execute o build com `FC27_REQUIRE_FIXED_SIGNER=1`. Sem a chave original, o build falha
antes de rodar o Gradle. Se a chave informada gerar outro certificado, nenhuma saída nova com nome de distribuição
é copiada. No GitHub Actions, marque `require_fixed_signer` ao iniciar o workflow manualmente para
exigir a mesma conferência. Um APK de debug continua permitido em builds de desenvolvimento.

```sh
scripts/verify_apk_signer.sh "$(command -v apksigner)" fc27-amaral-<versão>.apk
sha256sum -c fc27-amaral-<versão>.apk.sha256
```
