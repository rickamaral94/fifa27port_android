# Relatório de estado — versão 0.1.0

Cada resultado está numa de três colunas, conforme onde foi obtido:

- **Odin:** verificado no AYN Odin 2 Portal Pro do dono do projeto;
- **Outro hardware:** verificado aqui, num PC Linux x86_64 e em ARM64 emulado por `qemu-aarch64`;
- **Publicado:** o que as referências afirmam, sem verificação nossa.

Até esta versão, **nada foi executado no Odin**. Faltam o aparelho e os arquivos do jogo. Esta coluna será
preenchida com os diagnósticos exportados no teste de [TESTE-NO-ODIN.md](TESTE-NO-ODIN.md).

## APK e importador

| Critério | Odin | Outro hardware | Publicado |
|---|---|---|---|
| APK arm64-v8a, `io.github.rickamaral94.fc27`, assinado com a chave fixa | — | ✅ build 0.1.0 (1000). SHA-256 e certificado abaixo. `aapt2` confirma `native-code: arm64-v8a` e a activity inicial `Fc27Activity`. | — |
| Identificação: plataforma, base, update, Title ID, versão, Build IDs e NRO | — | ✅ NSPs sintéticos (testes `ident`): OK, build desconhecida, só base, mistura de builds, base e update trocados, update de outro jogo, outro jogo, Switch 2, chaves erradas (sem vazar o valor), arquivo inexistente | — |
| Leitura em blocos, offsets de 64 bits, espaço livre, área temporária | — | ✅ Testes `install` e `space`: contas acima de 4 GiB e perto de 2⁶⁴; a falta de espaço é recusada antes de escrever | — |
| Cancelar e faltar espaço preservam a instalação que funciona | — | ✅ Cancelamento no meio da escrita do `.nup` (pelo callback de progresso); staging incompleto descartado; queda simulada entre as duas renomeações seguida de recuperação | — |
| Reabrir sem reimportar | — | ✅ `fc27_install_ready` com a instalação promovida | — |
| Trocar o update preserva saves e invalida caches | — | ✅ Mesma build: caches mantidos. Build nova: caches invalidados e save preservado (teste). No app, o pack do runtime (`packs/<TID>`) também é apagado quando o `main` muda. | — |
| Diagnóstico sem dados privados | — | ✅ Teste `redact`: chaves, caminhos `/storage`, `/sdcard` e `content://`, e-mails e hexadecimais longos saem; Build IDs conhecidas ficam | — |

## Carregador ARM64 (executável próprio)

| Critério | Odin | Outro hardware | Publicado |
|---|---|---|---|
| NSO próprio: LZ4, SHA-256, MOD0, relocações, SVC, TPIDRRO, proteções e `ExitProcess` | — (botão **Autoteste ARM64**) | ✅ qemu-aarch64 `-cpu max`, com o NSO do clang do NDK e com o do GCC: soma `872d4cfe6e9a6270`, 8 SVCs atendidos | — |
| Marco "primeiro serviço ausente" | — | ✅ variante 1: `primeiro serviço ausente: svc 0x7f` | — |

## Boot, menu e partida (FC 27 real)

| Critério | Odin | Outro hardware | Publicado (Peanuts, perfil `0100C49025D3E000`) |
|---|---|---|---|
| Log com Build ID, backend, módulos e último marco | — | — | O runtime registra `main`, `sdk`, o NRO, o driver e o regulador em `logs/<TID>-*.log`. O diagnóstico do app junta esses logs. |
| `Engine.Render.Core2.PlatformNvn.nro` e carregamento dinâmico | — | ✅ a identificação acha o NRO no RomFS sintético e lê o Build ID | O NRO é recolhido do RomFS e reescrito com os módulos. |
| Estádio com imagem e som | — | — | AYN Thor (8 Gen 2), 1.8f.2caf, Turnip 27.0.0-R2: estádio, torcida, apresentação e partida. |
| Partida clássica offline completa | — | — | Thor, 1.8f.2caf, Turnip R2: **primeiro tempo inteiro** sem crash. O Mac chegou a 67 minutos de jogo. Não há partida completa até o fim publicada. |
| Driver do sistema × Turnip | — | — | Driver do sistema (Qualcomm 27/12/23): menus a 57–60 fps; cai ao carregar a partida. Turnip R2 e R5: funcionam. |
| Segundo controle | — | — | Crash corrigido (issue #239, `account::GetUserId`), ainda não reverificado num telefone. |
| 60 fps com o relógio certo | — | — | Thor, 1.8f.2caf: 59,6–59,8 fps numa partida, com a linha `fps_lock`. Sem a linha: 30 fps na velocidade certa. A torcida "treme" a 60 (em aberto). |

## Desempenho

Ainda não medido. A meta é uma sessão de 10 minutos ou mais no Odin, registrando:

- FPS e frametime p50, p95 e p99;
- pico de RAM;
- cache frio contra cache aquecido;
- CPU e GPU;
- relógio da partida por minuto real.

O runtime já tem instrumentação de tempo de quadro: com `DM_NVN_TSV` no ambiente do jogo, ele grava uma linha por
quadro e, a cada 300 quadros, um resumo com p50, p95 e máximo (`dm/gfx/nvn/hle_nvn.c`). Na próxima rodada:
- ligar essa instrumentação pelo app;
- calcular o p99 a partir das linhas por quadro;
- somar o pico de RAM (`/proc/self/status`, VmHWM) ao diagnóstico.

O valor publicado é do Thor com 16 GB. O Odin 2 Portal Pro tem 12 GB, e o perfil reserva 7 GiB de memória do jogo
(`mem_reserve 0x1c0000000`). O README do Peanuts recomenda 12 GB.

## Build entregue

| Item | Valor |
|---|---|
| Arquivo | `fc27-amaral-0.1.0.apk` |
| SHA-256 do APK | `ver o .sha256 ao lado do APK e a mensagem do commit/CI` |
| Certificado (SHA-256) | `29:1F:A8:7A:DD:53:5F:EA:4C:DB:43:A6:6A:AA:00:F6:82:5E:C7:24:B2:1C:61:E7:29:FC:56:98:29:C3:82:50` |
| Runtime | Peanuts Native `0aa7a8dbda9d9314033239b3be1ef3b5f0c78775` |
| Testes | host: 79 verificações, 0 falhas (ASan + UBSan); ARM64/qemu: 82 verificações, 0 falhas, com o NSO do clang e com o do GCC |

## Pontos em aberto

1. Prepare em um toque. Hoje o **Jogar** abre o Prepare do runtime na primeira vez, e o firmware é pedido nessa
   tela.
2. Serviço em primeiro plano para a importação longa (31,8 GB de RomFS). Hoje a tela fica ligada e a importação
   continua enquanto o app estiver aberto. Se o Android encerrar o app, a próxima abertura descarta a importação
   incompleta e mantém a anterior.
3. Rodar o rewriter do runtime sobre o NSO de teste, para ligar o autoteste ao `patch_nso.py`.
4. Registrar os commits do Cherry Native e do Banana Native.
