// fc27core: o núcleo próprio do FC 27 Amaral (identificação da build, instalação transacional, diagnóstico).
// C11 puro. A leitura de NSP/NCA/RomFS é a do libnximport do Peanuts Native (third_party/peanuts-native/dm/peanuts/import, MIT),
// usada pela API pública dele (nximport.h). Nada aqui conhece chaves além do caminho do prod.keys que repassa ao nximport.
//
// Convenções: toda função devolve 0 em sucesso e -1 em falha, com o motivo em fc27_last_error() (thread-local, em português).
// Tamanhos e offsets são de 64 bits. Nenhuma mensagem contém valores de chaves.
#ifndef FC27_H
#define FC27_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FC27_TITLE_ID        0x0100C49025D3E000ull   // EA SPORTS FC 27, Switch 1 (ficha do Peanuts Native)
#define FC27_UPDATE_TITLE_ID 0x0100C49025D3E800ull
#define FC27_NRO_NAME        "Engine.Render.Core2.PlatformNvn.nro"

const char *fc27_last_error(void);

// ---------------------------------------------------------------------------------------------------------------------------
// Módulos executáveis (NSO, NRO, NPDM). Só cabeçalhos e segmentos; nada é executado aqui.
typedef struct Fc27Segment { uint32_t file_off, mem_off, size, file_size; } Fc27Segment;
typedef struct Fc27Nso {
    char name[64];             // nome do módulo no cabeçalho (pode vir vazio)
    uint8_t build_id[32];
    char build_hex[33];        // os 16 primeiros bytes em hex minúsculo: a forma que o Peanuts usa nos perfis
    uint32_t flags;            // bits 0-2: segmento comprimido (LZ4); bits 3-5: segmento com hash
    Fc27Segment seg[3];        // text, ro, data
    uint32_t bss_size;
    uint8_t hash[3][32];
} Fc27Nso;
int fc27_nso_parse(const uint8_t *p, size_t n, Fc27Nso *out);
// Só o cabeçalho (os 256 primeiros bytes bastam): build ID, nome, segmentos, sem conferir que cabem no arquivo
int fc27_nso_parse_header_only(const uint8_t *p, size_t n, Fc27Nso *out);
// Descomprime e confere (SHA-256 quando o NSO declara) os três segmentos para uma imagem contígua. *image é malloc; *image_size inclui o bss.
int fc27_nso_load(const uint8_t *p, size_t n, const Fc27Nso *h, uint8_t **image, size_t *image_size);

typedef struct Fc27Npdm { char name[17]; uint64_t program_id; uint8_t flags; uint32_t main_thread_stack; } Fc27Npdm;
int fc27_npdm_parse(const uint8_t *p, size_t n, Fc27Npdm *out);

typedef struct Fc27Nro { uint32_t size; uint8_t build_id[32]; char build_hex[33]; } Fc27Nro;
int fc27_nro_parse(const uint8_t *p, size_t n, Fc27Nro *out);

// ---------------------------------------------------------------------------------------------------------------------------
// Perfis conhecidos (gerados do perfil do Peanuts Native: dm/games/0100C49025D3E000/game.tsv, ver tools/gen_profiles.py)
typedef struct Fc27Build {
    uint32_t version;          // versão do CNMT do update (v655360…)
    const char *display;       // 1.8f.2caf…
    const char *main_build;    // build ID do main (32 hex)
    const char *sdk_build;
    int fps_lock;              // 1: o Peanuts tem a linha do regulador de quadros desta build (60 fps na velocidade certa)
    const char *status;        // o que o Peanuts publicou sobre esta build (texto curto)
} Fc27Build;
int fc27_builds(const Fc27Build **out);   // → quantidade
const Fc27Build *fc27_build_by_main(const char *main_hex);
const Fc27Build *fc27_build_by_version(uint32_t version);
const char *fc27_profile_source(void);    // commit do Peanuts Native de onde a tabela veio

// ---------------------------------------------------------------------------------------------------------------------------
// Identificação: o que o jogador escolheu
enum {
    FC27_ID_OK = 0,              // base (+ update) do FC 27 de Switch 1, build conhecida pelo perfil
    FC27_ID_UNKNOWN_BUILD = 1,   // FC 27 de Switch 1, mas a build do main não está no perfil: segue com o perfil genérico (30 fps), registrada
    FC27_ID_BASE_ONLY = 2,       // só a base: o perfil publicado é das updates; o app mostra isso
    FC27_ID_MISMATCH = 3,        // update de outro jogo, ou base e update trocados
    FC27_ID_WRONG_GAME = 4,      // não é o FC 27
    FC27_ID_SWITCH2 = 5,         // edição de Switch 2 (outro alvo)
    FC27_ID_ERROR = 6,           // não deu para ler (chaves, arquivo, formato): ver message
};
typedef struct Fc27Ident {
    int verdict;                       // FC27_ID_*
    char platform[16];                 // "switch1", "switch2" ou "?"
    char name[128];                    // do NACP, quando houver
    char base_tid[17], update_tid[17];
    uint32_t base_version, update_version;
    int has_update;
    char display[32];                  // versão de exibição (do perfil) ou "v<N>"
    char main_build[33], sdk_build[33];
    char npdm_name[17]; char npdm_program[17];
    int nro_found; char nro_build[33]; uint64_t nro_size; char nro_path[256];
    int nrr_count;
    int fps_lock;                      // a build tem a linha de 60 fps no perfil
    uint64_t content_size;             // tamanho do conteúdo como o .nup vai guardar (estimativa do CNMT, base + update)
    char message[768];                 // explicação em português para a tela e o log
} Fc27Ident;
// keys: caminho do prod.keys (title.keys ao lado é lido junto). update pode ser NULL. work: pasta temporária (o ExeFS é extraído lá e apagado).
int fc27_identify(const char *keys, const char *base, const char *update, const char *work, Fc27Ident *out);
// Classificação pura (sem arquivos), usada pelo fc27_identify e pelos testes.
void fc27_classify(Fc27Ident *id);
// Linhas "chave\tvalor" para ident.tsv e o diagnóstico (sem chaves, sem caminhos do usuário)
int fc27_ident_tsv(const Fc27Ident *id, char *out, size_t cap);
int fc27_ident_read_tsv(const char *path, Fc27Ident *out);

// ---------------------------------------------------------------------------------------------------------------------------
// Instalação transacional em <root>: current/ (a instalação que funciona), staging/ (a que está sendo feita), previous/ (só durante a troca)
typedef struct Fc27Space { uint64_t free_bytes, need_bytes, margin_bytes; } Fc27Space;
// need = conteúdo + margem max(512 MiB, 2%). Devolve 0 se cabe, -1 com a mensagem exata se não cabe ou se statvfs falhar.
int fc27_space_check(const char *dir, uint64_t content, Fc27Space *out);
// Termina ou desfaz uma troca interrompida (app morto). Devolve o que fez em *what (texto curto) e 0; -1 só em erro de disco.
int fc27_install_recover(const char *root, char *what, size_t cap);
// Cria staging/ vazia (apaga um staging antigo). current/ não é tocada.
int fc27_install_begin(const char *root);
// Fecha o staging: grava ident.tsv e COMPLETE com fsync, depois troca current ← staging. Se a build do main mudou, apaga em current/
// os caches derivados (pastas listadas em fc27_cache_dirs), nunca os saves. *invalidated recebe quantos caches foram apagados.
int fc27_install_commit(const char *root, const Fc27Ident *id, int *invalidated);
// Cancela: apaga staging/. current/ fica intacta.
int fc27_install_abort(const char *root);
// 1 se current/ tem uma instalação completa (COMPLETE + ident.tsv + game.nup)
int fc27_install_ready(const char *root, Fc27Ident *id_or_null);
extern const char *const fc27_cache_dirs[];   // nomes, relativos a current/, dos caches que dependem da build

// ---------------------------------------------------------------------------------------------------------------------------
// Diagnóstico: tira do texto o que é privado. allow: build IDs que podem aparecer (32 hex cada, separados por espaço; NULL = só os do perfil).
// Remove: valores hex de 32+ dígitos fora da lista (chaves, rights IDs, title keys), linhas com nomes de chave, caminhos do armazenamento do
// usuário (fica só a extensão), e-mails. Devolve o tamanho escrito (sem o NUL) ou -1 se cap não basta.
long fc27_redact(const char *in, size_t n, const char *allow, char *out, size_t cap);

// ---------------------------------------------------------------------------------------------------------------------------
// Autoteste ARM64 (selftest.c): carrega um NSO próprio (native/arm64test) pelo caminho do jogo e o executa. variant 0: caminho completo;
// variant 1: o executável pede um serviço que não existe. Devolve 0 (ExitProcess), 1 (parou e registrou o primeiro serviço ausente) ou -1.
int fc27_selftest_run(const uint8_t *nso, size_t n, int variant, char *report, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
