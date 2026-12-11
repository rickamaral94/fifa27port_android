# Teste no Odin 2 Portal Pro

Leva uns 15 minutos. O objetivo desta versão é saber **até onde o FC 27 real vai** no runtime próprio e qual é o
primeiro serviço que falta. Ainda não há imagem nem som do jogo (ver [ARQUITETURA.md](ARQUITETURA.md)).

O Peanuts Native pode continuar instalado: este app é outro (`io.github.rickamaral94.fc27`) e não usa nada dele.

## 1. Instalar

1. Copie `fc27-amaral-<versão>.apk` para o Odin e instale. Se uma versão 0.1.0 estiver instalada, a 0.2.0 atualiza
   por cima (mesma chave). Confira antes, se quiser: `sha256sum -c fc27-amaral-<versão>.apk.sha256`.
2. Abra **FC 27 Amaral**.

## 2. Autoteste do runtime

1. Toque em **Autoteste do runtime**. Abre a tela do jogo, que roda o programa de teste ARM64 do APK pelo mesmo
   caminho do jogo (recompilação → carregador → execução nativa).
2. Esperado, em poucos segundos: **AUTOTESTE APROVADO** e `resultado: terminou (ExitProcess)`.
3. Anote também a primeira linha (`host: página …, TLS_SLOT_APP …, contador … Hz`). O esperado no Odin é página 4096,
   slot livre e 19200000 Hz.
4. Toque em **Voltar** (ou B).

Se reprovar, pare aqui e exporte o diagnóstico (passo 5).

## 3. Preparar o jogo

1. **Escolher o NSP do jogo-base**, **Escolher o NSP do update** e **Escolher prod.keys** (o `title.keys` só se o NSP
   não trouxer o ticket).
2. **Preparar jogo**. O app identifica a cópia (versão, Build IDs, NRO do renderizador), extrai o ExeFS e o NRO e
   recompila os módulos. A RomFS não é copiada. Anote:
   - o resultado da identificação (versão, `main`, `sdk`, módulos);
   - quanto tempo levou;
   - se aparecer uma pergunta sobre build desconhecida ou só base, o que ela dizia.
3. Teste a interrupção uma vez: toque em **Preparar jogo** de novo e em **Cancelar** no meio. A tela deve dizer que a
   instalação atual foi preservada, e **Jogar** continua disponível.

## 4. Jogar

1. Toque em **Jogar**. A tela do jogo inicia o runtime sobre a instalação.
2. Espere a tela mostrar o resultado. Anote o bloco inteiro:
   - `resultado` (o esperado hoje é `parou no primeiro ausente`);
   - `marco`;
   - `primeiro ausente` (por exemplo, `serviço fsp-srv`);
   - `onde`;
   - `svcs`, `ipc`, `threads`, `serviços`.
3. **Voltar**.

## 5. Controles

Na seção **Controles**, confira se o controle integrado aparece **uma vez** (com `[N entradas do Android]` se o
Android o divide). Escolha-o em **Escolher o controle preferido**, feche o app pela lista de recentes e abra de novo:
o preferido deve continuar marcado.

## 6. Exportar diagnóstico

**Exportar diagnóstico** grava um `.zip` (sem chaves e sem caminhos do seu armazenamento) com o resumo do aparelho,
o `ident.tsv`, o `recomp.txt` (o que a recompilação fez em cada módulo), o `fc27.log` com os marcos e os logs do
runtime. Mande o `.zip` e as anotações dos passos 2 a 5.
