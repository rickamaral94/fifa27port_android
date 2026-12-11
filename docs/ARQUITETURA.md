# Arquitetura — port por recompilação com runtime próprio

O FC 27 de Switch 1 é código AArch64, como o Snapdragon 8 Gen 2 do Odin. Por isso o port não traduz instruções:
ele recompila os módulos do jogo **uma vez**, no aparelho, trocando só as poucas instruções que dependem do sistema
operacional do Switch (o Horizon). O resto do código roda como está, nativo, sobre um **runtime próprio** que
implementa o Horizon em alto nível.

Nada do Peanuts Native, do Banana Native ou do Cherry Native entra no APK. Esses projetos foram estudados como
referência (ver [REFERENCIAS.md](REFERENCIAS.md)), e todo o código daqui foi escrito para este projeto. As únicas
exceções são o `nximport` (leitor de NSP do BOTW do Amaral, MIT) e o mbedTLS (Apache-2.0).

## Visão geral

```
 NSP base + NSP update + prod.keys   (seletor de arquivos do Android; nada sai do aparelho)
        │
        ▼
 ┌─────────────── app (processo principal) ─────────────────┐
 │ Preparar jogo                                            │
 │  1. identificar   nximport + fc27core/ident.cpp          │
 │  2. extrair       ExeFS (rtld, main, subsdk*, sdk, npdm) │
 │                   + Engine.Render.Core2.PlatformNvn.nro  │
 │  3. recompilar    fc27core/recomp.c → fx/<módulo>.fx     │
 │  4. trocar        staging/ → current/ (transacional)     │
 └──────────────────────────────────────────────────────────┘
        │  current/: exefs/, nro/, fx/*.fx, ident.tsv, recomp.txt, COMPLETE
        ▼
 ┌─────────────── processo :game ───────────────────────────┐
 │ fc27rt (native/rt)                                       │
 │  carregador .fx → espaço de endereços do guest           │
 │  thread principal na entrada do rtld (como o Horizon)    │
 │  svc → kernel HLE: memória, threads, sincronização,      │
 │        handles, IPC (HIPC/CMIF/TIPC), serviços           │
 │  para no primeiro svc/serviço/comando ausente e mostra   │
 │  módulo+offset, marco e contadores                       │
 └──────────────────────────────────────────────────────────┘
```

A RomFS (cerca de 32 GB) **não é copiada**. Ela continua dentro dos NSPs e vai ser lida no lugar pelo `fsp-srv`,
quando ele existir. Por isso a preparação pede pouco espaço: o ExeFS, o NRO e os `.fx`, que somam algumas centenas
de MB.

## Recompilação AOT (`native/fc27core/src/recomp.c`, formato em `include/fx.h`)

Para cada módulo (NSO do ExeFS ou o NRO do renderizador), o recompilador:

1. carrega a imagem: descomprime os segmentos (LZ4) e confere o SHA-256 de cada um;
2. percorre o texto palavra por palavra e reescreve:

   | Instrução do jogo | Por que não pode rodar como está | O que vira |
   |---|---|---|
   | `svc #n` | No Android, `svc` é uma chamada ao Linux. | Desvio para um stub que chama o kernel HLE do runtime. |
   | `mrs xN, tpidrro_el0` | No Horizon aponta a região TLS da thread; no Linux não existe para o usuário. | Stub que lê a região TLS do guest. |
   | `mrs/msr tpidr_el0` | No Android é o TLS do bionic e não pode mudar. | Stub que lê/escreve o TLS de usuário do guest, guardado no contexto da thread. |
   | `mrs xN, cntpct_el0` | O Linux não deixa ler o contador físico. | `mrs xN, cntvct_el0`, no lugar (os dois andam juntos). |

3. coloca os stubs em duas **ilhas**, uma antes e outra depois do módulo. Um `B` do AArch64 alcança ±128 MB, e o texto
   do `main` do FC 27 tem cerca de 186 MB. A ilha anterior atende os sites da primeira parte do texto, e a
   posterior, os do fim. Um site que nenhuma ilha alcança vira `BRK #0xF27` e entra numa tabela de traps; o runtime
   emula a instrução no handler de `SIGTRAP`. É lento, mas correto, e o relatório da recompilação diz quantos são;
4. grava o `.fx`: cabeçalho (nome, Build ID, SHA-256 da origem, tamanhos, estatísticas, bitmap dos svcs usados),
   ilha anterior, módulo até o fim do `.data`, ilha posterior e a tabela de traps. A recompilação é determinística.

O `recomp.txt` da instalação lista, por módulo: tamanhos, quantos sites de cada tipo foram reescritos, quantos stubs
foram para cada ilha, quantos ficaram por trap e quais svcs o código usa. Ele vai no diagnóstico.

## Runtime (`native/rt`)

| Arquivo | O que faz |
|---|---|
| `boot.c` | Lê o `ident.tsv`, reserva o espaço do guest, carrega os `.fx` na ordem do ExeFS (rtld, main, subsdk*, sdk), cria a pilha e a thread principal (tamanho, prioridade e núcleo do `main.npdm`) e espera o fim. |
| `fx.c` | Carregador: põe a imagem no *code region*, preenche o literal das ilhas com o ponto de entrada do kernel, aplica as proteções e descreve as regiões como o Horizon descreveria (texto `Code` R-X, ro `Code` R, data+bss `CodeData` RW, ilhas `Inaccessible`). O rtld do jogo procura os módulos com `QueryMemory`, então as ilhas não podem parecer módulos. |
| `entry.S` | Transições guest ↔ host: salva x0–x18, x30, sp, NZCV, FPSR, FPCR e os registradores vetoriais que o Horizon preserva; troca para a pilha e o x18 do host; chama o despachante; restaura. |
| `svc.c` | Despacho dos svcs (0x01–0x12, 0x15–0x1F, 0x21, 0x22, 0x24–0x2D, 0x30–0x37, 0x45) e o `GetInfo`. Svc fora da lista: primeiro ausente. |
| `mem.c` | Espaço de endereços: uma reserva de 32 GiB alinhada a 2 MB, dividida como a do Horizon (code, heap, alias, stack). O heap é um `memfd`, então `MapMemory` (que o `nn::os` usa para as pilhas) cria um apelido das mesmas páginas, como no console. |
| `kern.c` | Handles, threads (uma pthread por thread do guest), eventos, `WaitSynchronization`, o árbitro de mutex/condvar do `nn::os` (`ArbitrateLock/Unlock`, `WaitProcessWideKeyAtomic`, `SignalProcessWideKey`) e o de endereços (`WaitForAddress`, `SignalToAddress`). |
| `ipc.c` | IPC do lado do cliente: mensagens HIPC no buffer TLS da thread, CMIF (pedidos, controle, domínios) e TIPC (o `sm:` dos SDKs novos). |
| `services.c` | Os serviços. Hoje: o gerenciador `sm:` (CMIF e TIPC). Cada serviço novo entra aqui. |
| `trap.c` | Sinais: emula os sites por trap, encerra o svc emulado e transforma falhas e `BRK` do jogo em resultado (`GUEST_FAULT`/`GUEST_BREAK` com módulo+offset). |
| `log.c` | Log, marcos, o registro do primeiro ausente e a parada. |

### Contrato com o Android

- **x18:** o Android o reserva (shadow call stack); o Horizon não, e o código do jogo o usa. O runtime guarda o x18
  do host no contexto da thread, troca nas transições e no handler de sinais. Na volta de um sinal o kernel restaura
  o x18 do guest a partir do contexto salvo.
- **TLS:** `TPIDR_EL0` continua sendo o do bionic. O slot `TLS_SLOT_APP` (2) aponta a região TLS do guest; o
  contexto da thread fica logo depois. O autoteste confere se o slot está livre no aparelho.
- **Contador:** o FC 27 conta tempo a 19,2 MHz. O Snapdragon 8 Gen 2 também. O `fc27rt_host_check` registra a
  frequência do aparelho (sob qemu ela é outra, e o tempo do jogo escalaria).
- **Páginas:** o carregador arredonda as proteções para a página do host (4 KB no Odin; 16 KB também é tratado).
- **Processo:** o runtime roda no processo `:game` e inicia uma vez por processo. Ao voltar para a tela inicial o
  processo é descartado.

### Política de parada

Com `stop_at_missing` (o padrão no app), o boot para no **primeiro** svc, serviço ou comando de serviço que ainda
não existe e devolve:

- o resultado (`terminou`, `parou no primeiro ausente`, `break do jogo`, `falha no código do jogo`, `prazo`);
- o último marco (por exemplo, `sm:GetServiceHandle(fsp-srv)`);
- o primeiro ausente (por exemplo, `serviço fsp-srv`, `svc 0x7f`, `fsp-srv cmd 18`);
- onde o guest estava (`thread main, chamado de main+0x1a0`);
- os contadores (svcs, mensagens IPC, threads) e os serviços obtidos, em ordem.

Isso aparece na tela do jogo, vai para `fc27.log` como marco e entra no diagnóstico. É o que guia a implementação:
cada ausente vira o próximo item da lista.

## O que já roda e o que falta

| Parte | Estado |
|---|---|
| Identificação, extração, recompilação, instalação transacional | Pronto e testado com pacotes sintéticos. |
| Carregador, transições, svcs de memória/threads/sincronização, IPC, `sm:` | Pronto e testado com o programa de teste ARM64 (`native/guesttest`) sob qemu. |
| Boot do FC 27 real até o primeiro ausente | A testar no Odin (ver [TESTE-NO-ODIN.md](TESTE-NO-ODIN.md)). |
| `fsp-srv` (RomFS no lugar, saves) | Falta. O `nximport` já lê a RomFS no lugar; falta o serviço. |
| `set`, `set:sys`, `apm`, `time`, `pctl`, `acc:u0`, `lm`, `pl:u` e outros que o SDK pede no boot | Faltam. A ordem certa sai dos testes no Odin. |
| `hid` (controles) | Falta o serviço. A detecção dos controles e o preferido salvo já existem no app (`Controls.java`). |
| `audren:u` / `audout:u` (áudio) | Falta (AAudio). |
| `vi:u` / `nvdrv` / NVN → Vulkan (gráficos) | Falta. É a maior parte: o FC 27 desenha pelo NVN (API 55.15) no `Engine.Render.Core2.PlatformNvn.nro`, que precisa ser atendido por uma implementação própria sobre Vulkan, com um tradutor próprio de shaders Maxwell → SPIR-V e cache de pipelines. |
| Desempenho (720p/30 fps, p50/p95/p99, RAM, cache frio/quente) | Depende dos gráficos. |

## Firmware

O runtime não usa firmware do console. Quando o jogo pedir algo que no console vem do firmware (as fontes
compartilhadas do `pl:u`, por exemplo, que o FC 27 usa), isso aparece como o primeiro ausente, com o serviço e a
etapa. A decisão de como atender cada um (dados próprios ou arquivos do console do jogador) fica registrada aqui
quando acontecer.

## Instalação no aparelho

`Android/data/io.github.rickamaral94.fc27/files/fc27/`:

| Caminho | Conteúdo |
|---|---|
| `current/` | A instalação que funciona: `exefs/`, `nro/`, `fx/`, `ident.tsv`, `recomp.txt`, `COMPLETE`. |
| `staging/` | Só durante a preparação; vira `current/` no fim. Cancelar, faltar espaço ou falhar a apagam. |
| `previous/` | Só durante a troca. A recuperação ao abrir o app conclui ou desfaz uma troca interrompida. |
| `saves/0100C49025D3E000/` | Saves. Ficam fora de `current/` e nunca são apagados por uma troca de update. |
| `logs/` | Logs do runtime (os 12 últimos). |
| `fc27.log` | Log do app, com os marcos. |

As chaves ficam em `files/keys/` (armazenamento interno do app), fora de backups e de transferências de aparelho.

Uma troca de update que muda o `main` apaga os caches da build anterior (`shader-cache`, `pipeline-cache`). A mesma
build os mantém.
