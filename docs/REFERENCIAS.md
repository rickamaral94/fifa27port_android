# Referências: commits, licenças e o que cada uma ensinou

Os repositórios de referência não foram alterados. O Peanuts entra aqui só como submódulo fixado num commit. O BOTW
foi lido num checkout separado, na revisão pedida.

## Peanuts Native — o runtime do app

- **Repositório:** `https://github.com/igawa6/peanuts-native`
- **Commit:** `0aa7a8dbda9d9314033239b3be1ef3b5f0c78775`, release 0.2.0 "Peanut Butter". Está em
  `third_party/peanuts-native`.
- **Licença:** os arquivos são MIT (© 2026 seedds, Swap2-Native contributors, EddizEge). O app distribuído é
  GPL-3.0-or-later, porque inclui o tradutor de shaders da linhagem Ryujinx/switch2mac, o ooz e, opcionalmente, o
  LSFG. Os componentes estão listados em `android/NOTICE.md`.
- **Linhagem:** nxnative (MIT, seedds) → Banana Native (Switch 2) → Peanuts Native (Switch 1).

### Perfil do FC 27

Fica em `dm/games/0100C49025D3E000/`:

- `game.tsv`: builds, mapa de memória, `fps_target 30`, `present_interval display`, o marcador de RomFS e os grupos
  de shaders;
- `README.md`: o que foi verificado e onde;
- tabelas de shaders;
- `vk_prewarm.bin`.

O jogo usa Frostbite 2025.1.2, SDK 22.2.0 e NVN API 55.15. O RomFS tem 197 arquivos (31,8 GB). O renderizador NVN
fica em `Engine.Render.Core2.PlatformNvn.nro`.

| Versão | CNMT | Build ID do `main` | Build ID do `sdk` |
|---|---|---|---|
| 1.8d.310c | v393216 | `a48c0de3bc353efa0e4d359bde05ef24` (só na linha `fps_lock`) | `fed212d6e0963706f9f4b16ea5d65879` |
| 1.8d.6523 | v458752 | `570dc9f1750fa7ea9df20b95b482d039` | igual |
| 1.8d.f570 | v524288 | `464512b32a94dd3b6517a5b5d711d0d0` | igual |
| 1.8f.2caf | v655360 (o "package") | `731ae9feaa0c8856657f5123951cf2d2` | igual |

Essa tabela é gerada no build por `tools/gen_profiles.py` e compilada na `libfc27core.so`. O botão de diagnóstico
mostra de qual commit ela veio.

### Diferenças entre as builds

- O regulador de 30 → 60 fps fica em endereços diferentes em cada `main`. Para cada build existe uma linha
  `fps_lock` própria, obtida por desmontagem.
- A 1.8d.f570 tem 8 pixel shaders a mais que a 1.8d.6523.
- A 1.8f.2caf tem exatamente os 7.883 shaders do perfil.
- A 1.8d.f570 nunca rodou num telefone, segundo o próprio perfil.

### Turnip ou driver do sistema (publicado)

- **Turnip 27.0.0-R2:** 1.8f.2caf rodou o primeiro tempo inteiro.
- **Turnip R5:** 1.8d.6523 rodou uma partida.
- **Driver do sistema** (Qualcomm, build de 27/12/23, anterior ao 512.800): os menus funcionam, mas o driver cai
  ao carregar a partida (SIGSEGV em `libc.so`, chamado de `vulkan.adreno.so`).

## BOTW do Amaral — consultado

- **Repositório:** `rickamaral94/Botwnspxci`
- **Revisão:** `1b5a894aa26e75506f950375072b5f8e4104e660`
- **Licença:** MIT (Peiikai). Baseado no LAS Recomp.
- **Lido:**
  - `docs/IMPORT-NSP-XCI.md` e `tools/nximport`: o importador em C++ com mbedTLS (IVFC/BKTR);
  - `package_import.cpp`: a instalação transacional (`extracted.importing`, COMPLETE, promover, recuperar);
  - logs, empacotamento e o documento de assinatura, cuja chave fixa fica fora do repositório.
- **Dependências de Zelda** (não servem ao FC 27): Title ID `01007EF00011E000`, `game_version_of_build`,
  `botw_dump.py` e a recompilação estática específica do jogo.
- **O que veio para cá:** o desenho da instalação transacional e a política de assinatura, reescritos do zero em C
  (`native/fc27core/src/install.c`).

## Cherry Native — consultado por notas de release

- **Forks públicos:** `skoghostz`, `MRBHS` e `Mrppkk`.
- **Release 1.1.1 (build 331):** "Switch 1 support from the Peanuts Native 0.1.11 host". É a release que trouxe o
  Switch 1.
- **O que não foi registrado:** o commit dessa release e a licença do fork. As páginas de release não informam o
  commit, e esta sessão só tem acesso ao repositório do projeto. Nada do Cherry entra no APK.
- **Para o FC 27:** o host de Switch 1 do Cherry é anterior ao do Peanuts (0.1.11, contra 0.2.0 aqui). O perfil do
  FC 27 com resultados no Thor está no Peanuts.

## Banana Native — consultado por descrição pública

- **Endereço:** `git.eden-emu.dev/moceure/BananaNative`. É mantido por Wick3dPhant0m desde 30/11/2026.
- **Alvo:** Switch 2 (Title IDs que começam com `04`, NVN2). É dele que o Peanuts herda a execução ARM64 direta,
  os serviços e o Vulkan.
- **O que é só de Switch 2:** NVN2, os serviços e o layout de memória do Switch 2. O FC 27 de Switch 2 é outro
  alvo, e o app o recusa.
- **O que não foi registrado:** o commit. O repositório não foi clonado nesta rodada. Nada do Banana entra no APK
  além do que já está no Peanuts.

## Componentes reaproveitados

Veja [NOTICE.md](../NOTICE.md). Em resumo:

- o libnximport (MIT) foi compilado dentro da `libfc27core.so`;
- o fixture de NSP sintético dos testes do Peanuts (`dm/peanuts/import/tests/nsp_fixture.h`, MIT) é usado pelos
  nossos testes;
- os Vulkan-Headers são usados só para ler o nome e a versão do driver.
