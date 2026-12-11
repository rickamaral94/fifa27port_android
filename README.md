# FC 27 Amaral

App Android que roda localmente **a sua cópia** de EA SPORTS FC 27 para Nintendo Switch (1ª geração, Title ID
`0100C49025D3E000`). O alvo é o AYN Odin 2 Portal Pro (Android 13, Snapdragon 8 Gen 2, Adreno 740, sem root).

- `applicationId`: `io.github.rickamaral94.fc27` (o mesmo em todas as versões)
- ABI: `arm64-v8a`; Android 13 ou mais novo para jogar
- Não contém jogo, chaves, firmware, executáveis preparados, shaders derivados nem assets. Não baixa nada disso.

## Como usar

1. Instale o APK (`fc27-amaral-<versão>.apk`) e abra **FC 27 Amaral**.
2. Toque em **Escolher NSP base**, depois em **Escolher NSP de update** e em **Escolher prod.keys**. São os
   seletores de arquivo do próprio Android. O `title.keys` é opcional: só é necessário quando o NSP não traz o ticket.
3. Toque em **Preparar jogo**. O app:
   - identifica os arquivos: plataforma, base, update, Title ID, versão e Build IDs de `main` e `sdk`, além do NRO
     do renderizador `Engine.Render.Core2.PlatformNvn.nro`;
   - recusa update de outro jogo, outro jogo e a edição de Switch 2;
   - pede confirmação para uma build desconhecida ou para base sem update;
   - confere o espaço livre e monta o pacote do jogo, mostrando o progresso.

   **Cancelar** pode ser tocado a qualquer momento e mantém a instalação anterior.
4. Toque em **Jogar**. Na primeira vez, o runtime ainda reescreve o código do jogo e traduz os shaders. Isso leva
   alguns minutos e mostra o progresso. Nessa etapa ele pede o seu **firmware**: o jogo usa as fontes do sistema
   (veja [docs/ARQUITETURA.md](docs/ARQUITETURA.md#firmware)). Ele também pede acesso a todos os arquivos.

Fechar e reabrir o app não pede para importar de novo. Trocar o update preserva os saves e refaz só os caches
daquela build.

**Exportar diagnóstico** gera um `.zip` com o resumo do aparelho, o driver Vulkan, a build identificada, o último
marco e os logs. Antes de gravar, tira chaves, caminhos dos seus arquivos, e-mails e números hexadecimais longos
que não sejam Build IDs conhecidas.

## Como compilar

```sh
git clone --recursive https://github.com/rickamaral94/fifa27port_android
cd fifa27port_android
scripts/test_native.sh                  # testes do núcleo: PC (ASan+UBSan) e ARM64 sob qemu
ANDROID_HOME=~/Android/Sdk scripts/build_apk.sh   # APK em build/, com o .sha256 ao lado
```

O build precisa de:
- SDK do Android com a plataforma 36, o build-tools 35, o NDK 28.2.13676358 e o CMake 3.22.1;
- JDK 17, Python 3, zsh, rsync e o .NET 10 SDK.

O .NET compila o tradutor de shaders do Peanuts com NativeAOT para ARM64. Na primeira vez, o build baixa CPython
3.14 para Android, Capstone e lz4, todos conferidos por SHA-256 pelo script do próprio Peanuts.

Para o APK atualizar uma instalação sem desinstalar, ele precisa ser assinado sempre com a mesma chave. Veja
[docs/ASSINATURA.md](docs/ASSINATURA.md).

## Documentos

| Arquivo | Conteúdo |
|---|---|
| [docs/ARQUITETURA.md](docs/ARQUITETURA.md) | Os dois caminhos avaliados e o escolhido. O que roda direto em ARM64, o que é traduzido e quais serviços o Android fornece. |
| [docs/REFERENCIAS.md](docs/REFERENCIAS.md) | Projetos de referência, commits e licenças. |
| [docs/RELATORIO.md](docs/RELATORIO.md) | Estado de cada critério de aceite: o que foi verificado no Odin, em outro hardware e o que foi publicado pelas referências. |
| [docs/TESTE-NO-ODIN.md](docs/TESTE-NO-ODIN.md) | Passos curtos para o teste no aparelho. |
| [docs/ASSINATURA.md](docs/ASSINATURA.md) | A chave fixa do APK. |

## Estrutura

| Pasta ou arquivo | O que é |
|---|---|
| `android/` | O front-end próprio (`Fc27Activity`): seleção dos arquivos, Preparar, Jogar e diagnóstico. |
| `native/fc27core/` | O núcleo em C (`libfc27core.so`): identificação, instalação transacional, espaço livre, remoção de dados privados, autoteste ARM64 e JNI. Os testes com pacotes sintéticos ficam em `tests/`. |
| `native/arm64test/` | Um executável ARM64 próprio, no formato NSO, que percorre o caminho do carregador: segmentos LZ4, SHA-256, MOD0, relocações, chamadas de sistema (SVC) e TLS. |
| `third_party/peanuts-native` | O runtime, como submódulo fixado num commit. |
| `tools/overlay_peanuts.py` | Aplica a camada do FC 27 numa cópia do runtime. O submódulo não é alterado. |
| `scripts/` | Build do APK e testes. |

## Licença

GPL-3.0-or-later. O APK inclui o runtime do Peanuts Native, que é GPL-3.0-or-later por causa do tradutor de
shaders e de outros componentes. O código próprio deste repositório é distribuído sob a mesma licença. Veja
[LICENSE](LICENSE) e [NOTICE.md](NOTICE.md).

Este projeto não é afiliado à EA, à Nintendo nem aos autores das referências. Use apenas jogos e chaves extraídos
do seu próprio console.
