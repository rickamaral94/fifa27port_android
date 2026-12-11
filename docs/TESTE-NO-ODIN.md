# Teste no Odin 2 Portal Pro — passos curtos

## Antes de começar

Deixe no armazenamento interno ou no microSD (não na nuvem):

- o NSP base do FC 27;
- o NSP de update, de preferência o **1.8f.2caf**;
- `prod.keys` e, se tiver, `title.keys`;
- o firmware do seu console, em pasta ou `.zip`, da mesma versão das chaves.

Espaço livre: o RomFS do jogo tem cerca de 32 GB. O app informa o número exato antes de começar; reserve uns 50 GB.

## 1. Instalar e conferir

1. Confira o SHA-256 do APK com o arquivo `.sha256` que vem junto.
2. Instale e abra **FC 27 Amaral**.
3. Toque em **Autoteste ARM64**. O resultado esperado é `FC27-SELFTEST ok` e depois
   `primeiro serviço ausente: svc 0x7f`.

## 2. Importar

1. Escolha o **NSP base**, o **NSP de update** e o **prod.keys**.
2. Toque em **Preparar jogo** e anote a linha da versão identificada, por exemplo
   `1.8f.2caf (v655360)`.
3. Toque em **Cancelar** por volta de 20%. A mensagem deve dizer que a instalação anterior foi mantida.
4. Prepare de novo até o fim. Feche o app pela tela de recentes, reabra e confira se aparece
   **Pronto para jogar** sem importar de novo.

## 3. Primeira partida com o driver do sistema

1. Toque em **Configurações do runtime**:
   - permita o **acesso a todos os arquivos**;
   - em **Firmware**, adicione o seu;
   - em **GPU driver**, deixe o **driver do sistema**.
2. Toque em **Jogar**. Na primeira vez, o build leva de 5 a 40 minutos.
3. Vá até o menu e comece uma **Partida Clássica**.
4. Se travar, anote em que tela travou e exporte o diagnóstico. Segundo o Peanuts, no Thor esse driver cai ao
   carregar a partida.

## 4. Mesma partida com o Turnip

1. Em **Configurações do runtime › GPU driver**, baixe e escolha o Turnip (27.0.0-R2 ou mais novo).
2. Jogue uma Partida Clássica completa, com intervalo e volta ao menu, usando os controles do Odin.
3. Confira:
   - analógicos, direcional, gatilhos, passe, chute, troca de jogador e pausa;
   - em **Controles** do runtime, se o controle integrado aparece **uma vez só**;
   - se há como, conecte um segundo controle e veja se o jogo continua;
   - mude uma preferência (por exemplo, **Console mode › Handheld**), feche o app e confira se ela continua
     marcada.
4. Com um cronômetro, meça 1 minuto real e anote quanto o relógio da partida andou.
5. Observe se o som acompanha a imagem: chute e torcida.

## 5. Diagnóstico

Depois de cada etapa, toque em **Exportar diagnóstico** e salve o `.zip`. Ele não leva chaves, caminhos dos seus
arquivos nem e-mails.

Mande os `.zip` com estas anotações:

- driver usado;
- até onde chegou;
- o que travou;
- minutos de partida por minuto real.

## Opcional

Se o Peanuts Native 0.2.0 estiver instalado no mesmo Odin, rode a mesma partida nele e exporte o log, para
comparar.
