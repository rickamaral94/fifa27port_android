# FC 27 Amaral

Port para Android, por recompilação, de **a sua cópia** de EA SPORTS FC 27 para Nintendo Switch (1ª geração,
Title ID `0100C49025D3E000`). O alvo é o AYN Odin 2 Portal Pro (Android 13, Snapdragon 8 Gen 2, Adreno 740, sem root).

O código do jogo é AArch64, como o do Snapdragon. O app recompila os módulos do jogo no próprio aparelho, trocando só
as instruções que dependem do sistema do Switch, e os executa nativos sobre um **runtime próprio** que implementa o
sistema do Switch em alto nível. Não usa o núcleo do Peanuts Native nem de outro projeto: eles foram estudados como
referência ([docs/REFERENCIAS.md](docs/REFERENCIAS.md)).

- `applicationId`: `io.github.rickamaral94.fc27` (o mesmo em todas as versões, sempre com a mesma chave)
- ABI: `arm64-v8a`; Android 10 ou mais novo
- Não contém jogo, chaves, firmware, executáveis preparados, shaders derivados nem assets, e não baixa nada disso.

## Estado

| Parte | Estado |
|---|---|
| Identificar a cópia, extrair, recompilar, instalar de forma transacional | Pronto, testado com pacotes sintéticos |
| Runtime: carregador, memória, threads, sincronização, IPC, gerenciador de serviços | Pronto, testado com um programa ARM64 próprio |
| FC 27 real no Odin | Roda até o primeiro serviço que ainda não existe e mostra qual é |
| Serviços do sistema (arquivos, controles, áudio, vídeo) e gráficos (NVN → Vulkan) | A fazer. Detalhes em [docs/ARQUITETURA.md](docs/ARQUITETURA.md) |

**Ainda não dá para jogar.** O que existe hoje é a base do port e a medição de onde o jogo para. O
[relatório](docs/RELATORIO.md) separa o que foi verificado no Odin, em outro hardware e o que é publicado pelas
referências.

## Como usar

1. Instale o APK e abra **FC 27 Amaral**.
2. Escolha o NSP do jogo-base, o NSP do update e o `prod.keys` (seletor de arquivos do Android). O `title.keys` é
   opcional.
3. **Preparar jogo**: identifica plataforma, base, update, Title ID, versão, Build IDs e o NRO do renderizador; recusa
   update de outro jogo, outro jogo e a edição de Switch 2; pergunta antes de seguir com build desconhecida ou base
   sem update; confere o espaço; extrai o ExeFS e o NRO e recompila os módulos. **Cancelar**, faltar espaço ou um erro
   mantêm a instalação anterior.
4. **Jogar**: abre o runtime e mostra o resultado (marco, primeiro ausente, módulo+offset).

Fechar e reabrir o app não pede para preparar de novo. Trocar o update mantém os saves e apaga só os caches da build
anterior.

**Autoteste do runtime** roda um programa de teste ARM64 pelo mesmo caminho do jogo. **Exportar diagnóstico** gera um
`.zip` sem chaves e sem caminhos do seu armazenamento. Passo a passo: [docs/TESTE-NO-ODIN.md](docs/TESTE-NO-ODIN.md).

## Como compilar

```sh
git clone --recursive https://github.com/rickamaral94/fifa27port_android
cd fifa27port_android
ANDROID_HOME=~/Android/Sdk scripts/test_native.sh     # host + ARM64 sob qemu + ponta a ponta
ANDROID_HOME=~/Android/Sdk scripts/build_apk.sh       # build/fc27-amaral-<versão>.apk e o .sha256
```

Precisa de: SDK do Android (plataforma 35, build-tools 35, NDK 28.2.13676358, CMake 3.22.1), JDK 17, Python 3,
cmake, ninja e, para os testes ARM64, `qemu-aarch64-static`. Assinatura com a chave fixa: [docs/ASSINATURA.md](docs/ASSINATURA.md).

A ferramenta de linha de comando `fc27` (gerada pelo `test_native.sh`) faz os mesmos passos do app num PC ou por
`adb shell`: `identify`, `prepare`, `recomp`, `install-test` e `run` (este só em ARM64).

## Estrutura

| Pasta | O que é |
|---|---|
| `android/` | O app (Java, sem bibliotecas externas): tela inicial, tela do jogo (processo `:game`), controles, diagnóstico. |
| `native/fc27core/` | Módulos do Switch (NSO, NRO, NPDM, LZ4), identificação, preparação e instalação transacional, recompilação (`recomp.c`, formato `fx.h`). |
| `native/rt/` | O runtime: carregador `.fx`, kernel do Horizon em alto nível, IPC e serviços. |
| `native/app/` | A JNI da `libfc27.so`. |
| `native/guesttest/` | O programa de teste ARM64 (formato de módulo do Switch, sem libc). |
| `native/tests/`, `native/tools/` | Testes com pacotes sintéticos e a ferramenta `fc27`. |
| `native/nximport/` | Leitor de NSP/XCI/NCA/RomFS do BOTW do Amaral (MIT). |
| `third_party/mbedtls` | AES e SHA-256 (submódulo). |
| `data/fc27_builds.tsv` | Builds conhecidas do FC 27, com a fonte de cada linha. |

## Documentos

| Arquivo | Conteúdo |
|---|---|
| [docs/ARQUITETURA.md](docs/ARQUITETURA.md) | O desenho: recompilação, ilhas e traps, runtime, contrato com o Android, o que falta. |
| [docs/RELATORIO.md](docs/RELATORIO.md) | Estado de cada critério de aceite, por onde foi verificado. |
| [docs/TESTE-NO-ODIN.md](docs/TESTE-NO-ODIN.md) | O teste no aparelho. |
| [docs/REFERENCIAS.md](docs/REFERENCIAS.md) | Projetos de referência, commits, licenças e o que cada um ensinou. |
| [docs/ASSINATURA.md](docs/ASSINATURA.md) | A chave fixa do APK. |

## Licença

GPL-3.0-or-later ([LICENSE](LICENSE)). Componentes de terceiros: [NOTICE.md](NOTICE.md).

Este projeto não é afiliado à EA, à Nintendo nem aos autores das referências. Use apenas jogos e chaves extraídos do
seu próprio console.
