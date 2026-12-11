# Avisos de terceiros

O código do FC 27 Amaral (`android/`, `native/` exceto `native/nximport`, `scripts/` e `tools/`) é © 2026
rickamaral94 e colaboradores, distribuído sob a GPL-3.0-or-later ([LICENSE](LICENSE)).

## Incluído no APK e no build

| Componente | Origem | Licença | Onde |
|---|---|---|---|
| nximport (leitura de NSP, XCI, NCA, IVFC, BKTR e RomFS) | `rickamaral94/Botwnspxci` @ `1b5a894aa26e75506f950375072b5f8e4104e660`, `tools/nximport`, com mudanças (ver [docs/REFERENCIAS.md](docs/REFERENCIAS.md)) | MIT © 2026 Peiikai ([native/nximport/LICENSE](native/nximport/LICENSE)) | `native/nximport`; compilado dentro da `libfc27.so`. |
| mbedTLS 3.6.7 (só AES e SHA-256) | `Mbed-TLS/mbedtls` @ `068ff080b369adfac81509f9b57b2afabaf82dc5` | Apache-2.0 ou GPL-2.0-or-later (usada sob Apache-2.0) | Submódulo `third_party/mbedtls`; compilado dentro da `libfc27.so`. |

Os textos das licenças vão no APK, em `assets/licenses/`.

## Estudado, sem código incorporado

Peanuts Native, Cherry Native e Banana Native: ver [docs/REFERENCIAS.md](docs/REFERENCIAS.md). A lista de builds
conhecidas do FC 27 ([data/fc27_builds.tsv](data/fc27_builds.tsv)) registra fatos de identificação publicados no
perfil do Peanuts Native, com a fonte de cada linha.
