# Relatório de estado — versão 0.2.2

## 0.2.2: o segundo diagnóstico do Odin (0.2.1)

- **Com o update:** `RomFS patch (AesCtrEx end): o arquivo está corrompido ou incompleto`. A checagem do importador
  estava estrita demais: em updates recentes, a árvore AesCtrEx não termina no fim dos dados do update. Ela segue por
  cima da tabela indireta até a própria tabela, com a última faixa na geração do cabeçalho. Na 0.2.2 vale o limite
  da seção, e os dados próprios do update continuam limitados ao começo das tabelas. O teste
  `update_ctr_ex_over_the_tables` reproduz a mensagem exata com a checagem antiga e passa com a nova. Os pacotes
  sintéticos do `fc27_tests` usam esse layout.
- **Só com a base:** o LZ4 do `text` do `main` falha no 8º byte (5 literais e um offset de match além deles). Esses
  bytes passaram pela conferência de hash em toda leitura, então são os do arquivo. O formato no começo do segmento é
  que não é o bloco LZ4 esperado. A 0.2.2 acrescenta ao erro a tabela de segmentos, os 24 primeiros bytes do segmento
  e se os outros segmentos descomprimem. Não bloqueia o jogo com update, que usa o `main` do update.

## 0.2.1: o primeiro diagnóstico do Odin (0.2.0)

O diagnóstico da 0.2.0 no Odin (mesma base e mesmo update que rodaram na 0.1.0) mostrou duas falhas na preparação:

1. **Com o update:** a identificação parava logo depois de "preparar: início", e o motivo aparecia só na tela,
   fora do log. A causa provável: o update guarda o ExeFS e a RomFS através da **camada de compressão da NCA**
   (FS header 0x178: tabela de faixas planas, zeradas ou em blocos LZ4, acima da camada de hash). O importador da
   0.2.0 recusava essas seções. Na 0.2.1 a camada foi implementada em `nximport/src/compression.cpp` (`open_compressed`),
   em PFS0, RomFS e RomFS de update (BKTR). Testes novos: `compressed_base_game`, `compressed_update` e
   `lz4_block_roundtrip`. Com a camada desligada, esses testes falham. Os pacotes sintéticos do `fc27_tests` agora usam NCAs
   comprimidas, como o jogo.
2. **Só com a base:** `NSO: o segmento text não descomprime (LZ4: -1 de 194478320 bytes)`. O descompressor foi
   conferido contra blocos LZ4 de referência (lz4 1.9, modos rápido e HC; x86_64 e ARM64), sem diferença. Na 0.2.1:
   - os bytes do ExeFS são conferidos contra a tabela SHA-256 **em toda leitura**, e não só na abertura
     (`Sha256Reader`). Uma leitura instável do armazenamento é repetida ou vira um erro de integridade com o offset;
   - o erro do LZ4 agora diz onde parou (entrada/saída) e por quê;
   - erros de identificação, de abertura de arquivo e exceções inesperadas vão para o `fc27.log`.

   **Pendente no Odin:** repetir a preparação com base + update e mandar o diagnóstico novo.

A 0.2.0 troca o desenho: em vez de empacotar o runtime do Peanuts Native (0.1.0), o app tem o próprio caminho de
port por recompilação e o próprio runtime ([ARQUITETURA.md](ARQUITETURA.md)).

Cada resultado está numa de três colunas:

- **Odin:** verificado no AYN Odin 2 Portal Pro do dono do projeto;
- **Outro hardware:** verificado aqui: PC Linux x86_64 e ARM64 emulado (`qemu-aarch64 -cpu max`, binários do NDK
  28.2), e na CI do GitHub;
- **Publicado:** o que as referências afirmam sobre o runtime **delas**, sem verificação nossa.

**Nada foi executado no Odin até esta versão.** Esta coluna será preenchida com o diagnóstico do teste em
[TESTE-NO-ODIN.md](TESTE-NO-ODIN.md).

## APK

| Critério | Odin | Outro hardware | Publicado |
|---|---|---|---|
| APK arm64-v8a, `io.github.rickamaral94.fc27`, chave fixa | — | ✅ 0.2.2 (2002). Certificado `29:1F:A8:7A:…:C3:82:50`, o mesmo da 0.1.0. `libfc27.so` alinhada a 16 KB. Só código e dados redistribuíveis: a `libfc27.so`, o programa de teste e os textos de licença. | — |
| Roda sem os apps de referência instalados | — | ✅ Nenhuma dependência de outro pacote; nenhum código de referência (ver [NOTICE.md](../NOTICE.md)). | — |

## Importador e instalação

| Critério | Odin | Outro hardware | Publicado |
|---|---|---|---|
| Identificação: plataforma, base, update, Title ID, versão, Build IDs, módulos, NRO | — | ✅ `fc27_tests` com NSPs sintéticos: build conhecida (1.8f.2caf), build desconhecida (registrada com o Build ID), só base, outro jogo, update de outro jogo, Switch 2, chaves inexistentes | — |
| Leitura em blocos, offsets de 64 bits | — | ✅ `nximport_tests` (48 testes, inclusive leituras perto de 4 GiB e além, e NCAs comprimidas) | — |
| Espaço livre, área temporária, troca transacional | — | ✅ `prepara_cancela_falta_espaco_e_troca_update` | — |
| Cancelar ou faltar espaço preserva a instalação que funciona | — | ✅ Cancelamento na recompilação e falta de espaço simulada: `current/` intacta, `staging/` apagada | — |
| Reabrir sem preparar de novo | — | ✅ `fc27_install_ready` | — |
| Trocar o update preserva saves e invalida os caches afetados | — | ✅ Build nova do `main`: cache apagado, save mantido | — |
| Diagnóstico sem dados privados | — | ✅ `diagnostico_sem_dados_privados` | — |

## Recompilação e runtime

| Critério | Odin | Outro hardware | Publicado |
|---|---|---|---|
| Recompilação: svc, TPIDRRO, TPIDR_EL0, CNTPCT; ilhas; traps; determinística | — | ✅ `recomp_stubs_e_relatorio`, `recomp_traps`: codificação de cada stub conferida palavra por palavra | — |
| Carregador com executável ARM64 próprio (antes dos módulos reais) | — | ✅ `native/guesttest` sob qemu: relocações, `.data`/`.bss`, TLS, `tpidr_el0`, heap, `QueryMemory`, relógio, `MapMemory`, 11 threads, mutex com contenção (8000 incrementos), condvar, `WaitForAddress`/`SignalToAddress`, eventos com prazo, `sm:` em TIPC e em CMIF com domínio, `ExitProcess`. 25 execuções seguidas sem falha | — |
| Sites desviados por trap (o caso do `main` de 186 MB) | — | ✅ O mesmo programa com todos os sites e com metade deles por trap | — |
| Registrar módulo, etapa e primeiro serviço ausente | — | ✅ `serviço fsp-srv` com `main+0xdfc`; `svc 0x7f`; falha de memória com `main+0x…` | — |
| Ponta a ponta: NSP → preparar → executar | — | ✅ NSP sintético com o programa de teste como `main`, mais NRO e `.nrr` na RomFS: `fc27 prepare` → `fc27 run` | — |
| `Engine.Render.Core2.PlatformNvn.nro` e carregamento dinâmico | — | ⚠️ O NRO é achado, extraído e recompilado. Carregá-lo depende do `ro`/`ldr:ro`, que ainda não existe. | O NRO é carregado pelo jogo em runtime. |
| Boot do FC 27 real até o primeiro ausente | — | — | — |
| Log com Build ID, backend, módulos e último marco | — | ✅ Log do runtime e `recomp.txt`. Ainda não há backend gráfico. | — |

## Partida, gráficos, áudio e desempenho

| Critério | Odin | Outro hardware | Publicado (Peanuts Native, perfil `0100C49025D3E000`) |
|---|---|---|---|
| Estádio com imagem e som | — | — (faltam NVN → Vulkan, shaders e áudio) | AYN Thor (8 Gen 2), 1.8f.2caf, Turnip 27.0.0-R2: estádio, torcida, apresentação. |
| Partida clássica offline completa, controles, placar, intervalo, volta ao menu | — | — | Thor, 1.8f.2caf, Turnip R2: primeiro tempo inteiro. Nenhuma partida completa publicada. |
| Driver do sistema × Turnip | — | — | Driver do sistema Qualcomm (27/12/23): menus a 57–60 fps; cai ao carregar a partida. Turnip R2 e R5 funcionam. |
| Controle integrado reconhecido uma vez, preferido salvo | — | ✅ No app (`Controls.java`): agrupado por descritor, preferido em SharedPreferences. O serviço `hid` ainda não existe. | — |
| 720p/30 fps, sessão de 10 min, p50/p95/p99, RAM, cache frio/quente, CPU/GPU | — | — | — |

## Comandos de verificação

```sh
ANDROID_HOME=/opt/android-sdk scripts/test_native.sh               # TUDO OK
FC27_OUT=build/test-san scripts/test_native.sh --sanitize          # host com ASan + UBSan: TUDO OK
FC27_KEYSTORE=… FC27_KEYSTORE_PASS=… scripts/build_apk.sh           # APK + .sha256
```
