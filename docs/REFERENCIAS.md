# Referências: commits, licenças e o que cada uma ensinou

Os projetos de referência foram **estudados**, não incorporados. Nenhum deles foi alterado, e o APK roda sem nenhum
deles instalado. O código deste repositório foi escrito para ele, com duas exceções declaradas em
[NOTICE.md](../NOTICE.md): o `nximport` (BOTW do Amaral, MIT) e o mbedTLS (Apache-2.0).

## Peanuts Native — estudado, nada incorporado

- **Repositório:** `https://github.com/igawa6/peanuts-native`
- **Commit lido:** `0aa7a8dbda9d9314033239b3be1ef3b5f0c78775` (release 0.2.0). Na versão 0.1.0 deste projeto ele
  entrava como submódulo; a partir da 0.2.0 foi removido.
- **Licença:** arquivos MIT (© 2026 seedds, Swap2-Native contributors, EddizEge); o app distribuído por eles é
  GPL-3.0-or-later por causa de componentes como o tradutor de shaders.
- **O que ensinou** (ideias; o código daqui é outro):
  - que o código do Switch 1 roda nativo no ARM64 do Android se só as instruções ligadas ao Horizon forem
    reescritas;
  - o problema do alcance de ±128 MB do `B` com o `main` grande, que eles resolvem com áreas de patch antes da base;
    aqui viraram as duas ilhas e a tabela de traps;
  - que o x18 precisa de cuidado (eles o reescrevem por causa do macOS; aqui ele é trocado nas transições);
  - onde ficam saves e caches por Title ID.
- **Fatos de identificação usados:** as quatro builds publicadas do FC 27 (versão do CNMT e Build IDs de `main` e
  `sdk`), em [data/fc27_builds.tsv](../data/fc27_builds.tsv), com a fonte de cada linha. São fatos, não código.

### O que o perfil público deles diz do FC 27

- Frostbite 2025.1.2, SDK 22.2.0, NVN API 55.15. RomFS com 197 arquivos (31,8 GB). O renderizador NVN fica em
  `Engine.Render.Core2.PlatformNvn.nro`.
- AYN Thor (8 Gen 2), 1.8f.2caf, Turnip 27.0.0-R2: estádio, torcida e o primeiro tempo inteiro.
- Driver do sistema Qualcomm (build de 27/12/23): menus funcionam, cai ao carregar a partida.
- O jogo usa as fontes compartilhadas do sistema (`pl:u`).

Esses resultados são **deles**, com o runtime deles. Ver [RELATORIO.md](RELATORIO.md).

| Versão | CNMT | Build ID do `main` | Build ID do `sdk` |
|---|---|---|---|
| 1.8d.310c | v393216 | `a48c0de3bc353efa0e4d359bde05ef24` | `fed212d6e0963706f9f4b16ea5d65879` |
| 1.8d.6523 | v458752 | `570dc9f1750fa7ea9df20b95b482d039` | igual |
| 1.8d.f570 | v524288 | `464512b32a94dd3b6517a5b5d711d0d0` | igual |
| 1.8f.2caf | v655360 | `731ae9feaa0c8856657f5123951cf2d2` | igual |

## BOTW do Amaral — `nximport` incorporado

- **Repositório:** `rickamaral94/Botwnspxci`
- **Revisão:** `1b5a894aa26e75506f950375072b5f8e4104e660`
- **Licença:** MIT (© 2026 Peiikai), em `native/nximport/LICENSE`.
- **Incorporado:** `tools/nximport` (leitura de NSP/XCI/NCA, IVFC, BKTR, RomFS, com mbedTLS) em `native/nximport`,
  com estas mudanças:
  - o Title ID virou parâmetro (`ImportInput.title_id`, `game_name`), com as constantes do FC 27;
  - `probe_contents` (lê o CNMT de um pacote sem importar) e `Importer::romfs_image()`/`title_id()`;
  - removidos o importador de DLC, o `romfs_feed` e os testes ligados a eles.
  Os 44 testes que vieram com ele continuam passando (`nximport_tests`).
- **Também lido:** o desenho da instalação transacional e o documento de assinatura, que serviram de modelo para
  `native/fc27core/src/install.c` e [ASSINATURA.md](ASSINATURA.md).
- **Só de Zelda (não usado):** Title ID `01007EF00011E000`, `game_version_of_build`, `botw_dump.py` e a recompilação
  estática específica do jogo.

## Cherry Native — consultado por notas de release

- **Forks públicos:** `skoghostz`, `MRBHS` e `Mrppkk`.
- **Release 1.1.1 (build 331):** "Switch 1 support from the Peanuts Native 0.1.11 host".
- **Não registrado:** o commit dessa release e a licença do fork (as páginas de release não informam o commit, e esta
  sessão só tem acesso ao repositório do projeto). Nada do Cherry está neste repositório.

## Banana Native — consultado por descrição pública

- **Endereço:** `git.eden-emu.dev/moceure/BananaNative` (Wick3dPhant0m).
- **Alvo:** Switch 2 (Title IDs `04…`, NVN2). É a origem da execução ARM64 direta que o Peanuts herdou.
- **Para este projeto:** o FC 27 de Switch 2 é outro alvo, e o app o recusa na identificação.
- **Não registrado:** o commit (o repositório não foi clonado). Nada do Banana está neste repositório.

## Documentação pública usada

Formatos e ABI do Switch conforme o switchbrew (NSO, NRO, NPDM, SVC, IPC/HIPC/CMIF/TIPC, primitivas de
sincronização) e a especificação do AArch64 (codificação de `SVC`, `MRS/MSR`, `B/BL`, `BRK`).
