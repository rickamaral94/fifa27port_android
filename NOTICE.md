# Avisos de terceiros

O código próprio do FC 27 Amaral (`android/`, `native/`, `tools/` e `scripts/`) é © 2026 rickamaral94 e
colaboradores. Ele é distribuído sob a GPL-3.0-or-later ([LICENSE](LICENSE)).

## Incluído no APK e no build

| Componente | Origem | Licença | Onde |
|---|---|---|---|
| Peanuts Native: runtime, preparador e front-end de configurações | `igawa6/peanuts-native` @ `0aa7a8dbda9d9314033239b3be1ef3b5f0c78775` | MIT nos arquivos (© seedds, Swap2-Native contributors, EddizEge). O conjunto é GPL-3.0-or-later. | Submódulo `third_party/peanuts-native`. A lista completa dos componentes dele está em `third_party/peanuts-native/android/NOTICE.md` e em `assets/licenses` dentro do APK. |
| libnximport (leitura de NSP, NCA, BKTR e NCZ) | Peanuts Native, `dm/peanuts/import` | MIT | É compilada dentro da `libfc27core.so`. |
| Tradutor de shaders `libdmsh_xlate.so` | Ryujinx / switch2mac, via Peanuts | GPL-3.0 | No pacote do preparador. |
| zstd (decodificador) | Meta, via Peanuts | BSD | É compilado dentro da `libfc27core.so`. |
| mbedTLS | via Peanuts | Apache-2.0 ou GPL-2.0-or-later | Biblioteca do importador do runtime. |
| ooz | via Peanuts | GPL-3.0 | Biblioteca do preparador. |
| CPython 3.14, Capstone e lz4 | python.org e PyPI, baixados pelo script de stage do Peanuts e conferidos por SHA-256 | PSF, BSD-3-Clause e BSD-3-Clause (o LZ4 em si, BSD-2-Clause) | O preparador que roda no aparelho. |
| Vulkan-Headers | Khronos, via Peanuts | Apache-2.0 / MIT | Só os cabeçalhos, usados para ler a versão do driver. |

O build sai com `-PnxLsfg=false`, portanto o LSFG não entra no APK.

## Consultado, sem código copiado

| Projeto | Origem | Licença | Uso |
|---|---|---|---|
| BOTW do Amaral | `rickamaral94/Botwnspxci` @ `1b5a894aa26e75506f950375072b5f8e4104e660` | MIT (Peiikai) | O desenho da importação transacional (área de staging, marcador COMPLETE, promover e recuperar) e o documento de assinatura serviram de modelo. A implementação aqui é nova, em C, sobre o libnximport. |
