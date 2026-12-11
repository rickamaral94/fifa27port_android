# Arquitetura

## Os dois caminhos avaliados

### A. Integrar um runtime aberto que já tem perfil do FC 27 (Peanuts Native) — **escolhido**

O Peanuts Native (`igawa6/peanuts-native` @ `0aa7a8d`) já tem o perfil `0100C49025D3E000`, em
`dm/games/0100C49025D3E000/`. Esse perfil traz:

- as quatro builds conhecidas, cada uma com o Build ID de `main` e `sdk`;
- o mapa de memória (`mem_reserve`, `mem_alias`, `app_pool`, `sys_resource`);
- o NRO do renderizador recolhido do RomFS e reescrito com os módulos;
- o regulador de quadros por build (`fps_lock`) para 60 fps;
- uma semente de pipelines (`vk_prewarm.bin`, 358 chaves);
- a correção do crash ao entrar um segundo controle (`account::GetUserId`, issue #239).

A equipe publicou o primeiro tempo inteiro de uma Partida Clássica no AYN Thor, que tem o mesmo SoC do Odin 2
Portal Pro (Snapdragon 8 Gen 2, Adreno 740). Veja [RELATORIO.md](RELATORIO.md).

### B. Adaptar o recompilador do BOTW do Amaral

O BOTW do Amaral (`rickamaral94/Botwnspxci` @ `1b5a894`, baseado no LAS Recomp) faz recompilação estática. Hoje ele
está amarrado a Zelda em vários pontos:

- o Title ID `01007EF00011E000` está fixo;
- `game_version_of_build` só conhece as builds do BOTW;
- o dump e a análise passam por `botw_dump.py`;
- os patches de recompilação são específicos do jogo.

Para o FC 27 seria preciso:

- recompilar um `main` com 185,6 MB de texto;
- tratar um NRO carregado em tempo de execução (`Engine.Render.Core2.PlatformNvn.nro`, pelo serviço `ro`);
- reimplementar o NVN do Frostbite;
- refazer tudo isso a cada update do jogo.

Não há nenhuma partida publicada por esse caminho.

### Decisão

O caminho A é o mais curto até uma partida verificável. Também é o mais fácil de manter na próxima atualização do
jogo:

1. o perfil novo entra quando o submódulo `third_party/peanuts-native` é atualizado;
2. `tools/gen_profiles.py` recria a tabela de builds conhecidas a partir do `game.tsv`, sem editar código à mão;
3. sem a linha `fps_lock` da build nova, o jogo roda a 30 fps na velocidade certa (README do perfil, seção
   "Engine frame-limit row").

Este repositório fornece:

- o front-end;
- a importação com identificação;
- a instalação transacional;
- o diagnóstico com remoção de dados privados;
- o autoteste ARM64.

O runtime entra como submódulo fixado num commit. `tools/overlay_peanuts.py` aplica a camada do FC 27 numa cópia,
sem alterar o submódulo.

## Um APK só

O APK `io.github.rickamaral94.fc27` leva tudo o que o jogo precisa:

- a `libfc27core.so` própria;
- o host do jogo (`libnxhost_0100C49025D3E000.so`) e o lançador;
- o importador do runtime;
- o preparador que roda no aparelho: CPython 3.14, Capstone, o tradutor de shaders `libdmsh_xlate.so`,
  SPIRV-Tools e ooz.

Ele roda sem o Peanuts, o Cherry ou o Banana instalados. A tela inicial do Peanuts continua no APK, mas não é
exportada e não aparece no lançador. Ela abre pelo botão **Configurações do runtime** (driver, firmware, controles)
e pelo próprio fluxo de Jogar.

## Fluxo

```
Escolher NSP base / update / prod.keys    seletor do Android (SAF). As chaves são copiadas para files/keys,
                                          a mesma pasta que o runtime lê. O Android não inclui essa pasta em
                                          backups nem em transferências de aparelho.
Preparar jogo  (fc27core)
  1. recover    termina ou descarta uma importação interrompida
  2. begin      cria staging/, separado de current/
  3. identify   probe da base e do update; exefs só em cabeçalhos (main, sdk, main.npdm); RomFS: NRO e .nrr
                → veredito: OK / build desconhecida / só base / mistura / outro jogo / Switch 2
  4. spaceCheck tamanho do conteúdo + margem de max(512 MiB, 2%), contas de 64 bits
  5. importNup  game.nup em blocos (callback a cada ~1 MiB, cancelável)
  6. commit     fsync, ident.tsv, COMPLETE; current → previous, staging → current. Caches mantidos se o main
                for o mesmo, invalidados se mudar. Os saves ficam fora de current/.
Jogar
  FrontendLaunch(game = current/game.nup)
    primeira vez: o Prepare do runtime reescreve main, sdk e NRO; separa e traduz os shaders; aquece os pipelines.
                  O pack fica ao lado do jogo, em current/<TID>-work/.
    depois: inicia o jogo direto
```

Se o app for fechado no meio de uma importação, o `recover` da próxima abertura volta ao estado anterior. Isso
vale também para uma queda entre as duas renomeações. Os testes em `native/fc27core/tests` simulam cada caso.

## O que roda direto em ARM64

O Switch 1 usa AArch64 (Cortex-A57). O código do jogo é executado direto nos núcleos do Snapdragon, sem emulação de
CPU:

- `main`, `sdk` e o NRO do renderizador são reescritos antes de rodar (`patch_nso.py` no preparador);
- cada `svc` vira uma chamada para o host;
- cada leitura de `TPIDRRO_EL0` vira o ponteiro de TLS do host;
- as relocações do MOD0 são aplicadas;
- os segmentos recebem as proteções do Android (texto R-X, ro R, dados RW).

O NRO do Frostbite é carregado em tempo de execução pelo serviço `ro`. O runtime o recolhe do RomFS e o reescreve
junto com os módulos. Na identificação, o app confere se o NRO está presente, lê o Build ID dele e conta os `.nrr`.

O autoteste ARM64 (botão **Autoteste ARM64** e `scripts/test_native.sh arm64`) percorre esse mesmo caminho com um
executável próprio (`native/arm64test`):

1. NSO com LZ4 e SHA-256;
2. MOD0 e `R_AARCH64_RELATIVE`;
3. SVCs e TPIDRRO desviados para trampolins que preservam x0–x18, x30, NZCV, FPSR, FPCR e q0–q7/q16–q31;
4. execução até `ExitProcess`.

Uma variante pede um serviço inexistente. O relatório registra "primeiro serviço ausente: svc 0x7f", o mesmo tipo
de marco que o log do jogo deve registrar quando faltar um serviço.

## O que é traduzido ou compilado antes (AOT)

- **Shaders.** Os shaders NVN (Maxwell) do Frostbite são extraídos dos superbundles (`.cas`, compressão Oodle via
  ooz). O tradutor do Peanuts, de linhagem Ryujinx e compilado com NativeAOT, os converte em SPIR-V no próprio
  aparelho. Em seguida a semente `vk_prewarm.bin` cria os pipelines antes da primeira partida. Sem ela, a primeira
  partida ficava com o 3D preto; detalhes no README do perfil.
- **Código.** A reescrita dos módulos acontece uma vez por build, no aparelho. Ela fica no pack ao lado do jogo.
  Trocar o update invalida esse cache.

## Serviços que o Android fornece (HLE do runtime)

| Serviço do Switch | No Android |
|---|---|
| NVN (GPU) | Vulkan 1.3: o driver do sistema (Adreno) ou o Turnip, escolhido nas configurações do runtime, que pode baixá-lo |
| `audren` / áudio | AAudio |
| `hid` (controles) | InputDevice / KeyEvent / MotionEvent do Android. O controle integrado do Odin aparece como gamepad. |
| `fs` | RomFS e ExeFS lidos do `game.nup`; saves na área do app |
| `account` | Usuário local (com a correção do `GetUserId` para o segundo controle) |
| `time`, `set`, `os`, `thread`, `svc` | Relógio, configurações e threads do Android/bionic |
| `pl:u` (fontes compartilhadas) | Fontes extraídas do **firmware do usuário**; veja abaixo |
| `ro` | Carregamento do NRO já reescrito |
| `codec`, `movie` | AMediaCodec, para os vídeos do jogo |

## Firmware

Esta é a dependência de firmware encontrada até agora.

- **Arquivo:** as fontes compartilhadas do sistema (system data do firmware), que o runtime extrai para
  `files/firmware/fonts` (`standard.ttf` etc.).
- **Serviço:** `pl:u`. O Mii também tira peças do firmware, mas o FC 27 não usa Mii.
- **Etapa:** antes do primeiro Build do runtime, ao tocar em **Jogar** pela primeira vez. O Peanuts não começa o
  build sem fontes, porque "sem as fontes alguns jogos param no início".

A importação e a identificação feitas pelo FC 27 Amaral não usam firmware.

## Switch 1 e Switch 2

| Projeto | Alvo | Situação aqui |
|---|---|---|
| Banana Native | Switch 2 (Title IDs que começam com `04`, NVN2) | Não usado. |
| Cherry Native 1.1.1 (build 331) | Trouxe o Switch 1 a partir do host do Peanuts 0.1.11 | Não usado. |
| Peanuts Native | Switch 1; tem o perfil do FC 27 | É o runtime do app. |

O app recusa a edição de Switch 2 com uma mensagem própria (veredito `SWITCH2`).

## 30 e 60 fps

O runtime parte de `fps_target 30`, a taxa do jogo no Switch. Com a linha `fps_lock` da build, ele leva o
regulador e a simulação do Frostbite a 60.

Só subir o regulador sem a simulação dá 60 quadros por segundo, mas o relógio da partida anda na metade da
velocidade. Por isso a medição de "minutos de partida por minuto real" está nos critérios. O primeiro alvo é 720p
portátil a 30 fps reais. O limite de 30 fica no painel do jogo, no runtime.
