// fc27core: o núcleo do FC 27 Amaral do lado do app — módulos do Switch (NSO/NRO/NPDM), recompilação AOT (.fx), identificação da cópia do
// jogador, preparação transacional e diagnóstico. A leitura de NSP/XCI/NCA/RomFS é o nximport (native/nximport, do BOTW do Amaral, MIT).
//
// Convenções: 0 em sucesso, -1 em falha com o motivo em fc27_last_error() (thread-local, em português). Tamanhos e offsets de 64 bits.
// Nenhuma mensagem contém valores de chaves.
#ifndef FC27_H
#define FC27_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FC27_TITLE_ID        0x0100C49025D3E000ull   // EA SPORTS FC 27, Switch 1
#define FC27_UPDATE_TITLE_ID 0x0100C49025D3E800ull
#define FC27_NRO_NAME        "Engine.Render.Core2.PlatformNvn.nro"

const char *fc27_last_error(void);
int fc27_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// ---------------------------------------------------------------------------------------------------------------------------
// Módulos executáveis (formatos públicos documentados no switchbrew)
typedef struct Fc27Segment { uint32_t file_off, mem_off, size, file_size; } Fc27Segment;
typedef struct Fc27Nso {
    char name[64];
    uint8_t build_id[32];
    char build_hex[33];        // os 16 primeiros bytes do build ID, hex minúsculo
    uint32_t flags;            // bits 0-2: segmento comprimido (LZ4); bits 3-5: segmento com SHA-256
    Fc27Segment seg[3];        // text, ro, data
    uint32_t bss_size;
    uint8_t hash[3][32];
    int is_nro;
} Fc27Nso;
int fc27_nso_parse(const uint8_t *p, size_t n, Fc27Nso *out);
int fc27_nso_parse_header_only(const uint8_t *p, size_t n, Fc27Nso *out);
// NRO: mesmo descritor (segmentos sem compressão, offsets no arquivo = offsets na memória)
int fc27_nro_parse_module(const uint8_t *p, size_t n, Fc27Nso *out);
// Imagem contígua (text, ro, data; bss zerado) com os segmentos descomprimidos e conferidos. *image é malloc.
int fc27_module_load(const uint8_t *p, size_t n, const Fc27Nso *h, uint8_t **image, size_t *image_size);
long fc27_lz4_decompress(const uint8_t *src, size_t slen, uint8_t *dst, size_t dlen);
typedef struct Fc27Lz4Stop { size_t ip, op; const char *why; } Fc27Lz4Stop;
long fc27_lz4_decompress_at(const uint8_t *src, size_t slen, uint8_t *dst, size_t dlen, Fc27Lz4Stop *at);
void fc27_sha256(const void *p, size_t n, uint8_t out[32]);

typedef struct Fc27Npdm { char name[17]; uint64_t program_id; uint8_t flags; uint8_t main_prio, main_core; uint32_t main_thread_stack; } Fc27Npdm;
int fc27_npdm_parse(const uint8_t *p, size_t n, Fc27Npdm *out);

typedef struct Fc27Nro { uint32_t size; uint8_t build_id[32]; char build_hex[33]; } Fc27Nro;
int fc27_nro_parse(const uint8_t *p, size_t n, Fc27Nro *out);

// ---------------------------------------------------------------------------------------------------------------------------
// Recompilação AOT: NSO/NRO → .fx (fx.h). report recebe um resumo legível (estatísticas, ilhas, traps). Determinística.
int fc27_recomp(const uint8_t *src, size_t n, const char *name, const char *out_path, char *report, size_t cap);
// O mesmo em memória: *out é malloc (o .fx inteiro)
extern int fc27_recomp_force_traps;   // só para testes do caminho de trap
int fc27_recomp_mem(const uint8_t *src, size_t n, const char *name, uint8_t **out, size_t *out_size, char *report, size_t cap);

// ---------------------------------------------------------------------------------------------------------------------------
// Builds conhecidas do FC 27 (Switch 1). São fatos de identificação (versão do CNMT e build IDs dos módulos), registrados em
// data/fc27_builds.tsv com a fonte de cada linha.
typedef struct Fc27Build {
    uint32_t version;          // versão do CNMT do update (v655360…)
    const char *display;       // 1.8f.2caf…
    const char *main_build;    // build ID do main (32 hex)
    const char *sdk_build;
    const char *note;
} Fc27Build;
int fc27_builds(const Fc27Build **out);
const Fc27Build *fc27_build_by_main(const char *main_hex);
const Fc27Build *fc27_build_by_version(uint32_t version);

// ---------------------------------------------------------------------------------------------------------------------------
// Identificação
enum {
    FC27_ID_OK = 0,              // base (+ update) do FC 27 de Switch 1, build conhecida
    FC27_ID_UNKNOWN_BUILD = 1,   // FC 27 de Switch 1, build do main fora da lista: identificação concluída e registrada
    FC27_ID_BASE_ONLY = 2,       // só a base, de build fora da lista
    FC27_ID_MISMATCH = 3,        // update de outro jogo, ou base e update trocados
    FC27_ID_WRONG_GAME = 4,
    FC27_ID_SWITCH2 = 5,         // edição de Switch 2 (outro alvo)
    FC27_ID_ERROR = 6,
};
#define FC27_MAX_MODULES 14
typedef struct Fc27Ident {
    int verdict;
    char platform[16];
    char base_tid[17], update_tid[17];
    uint32_t base_version, update_version;
    int has_update;
    char display[32];
    char main_build[33], sdk_build[33];
    int module_count; char modules[FC27_MAX_MODULES][16];   // ExeFS na ordem de carga (rtld, main, subsdk*, sdk)
    char module_builds[FC27_MAX_MODULES][33];
    int has_rtld;
    char npdm_name[17]; char npdm_program[17]; uint32_t main_stack; uint8_t main_prio, main_core;
    int nro_found; char nro_build[33]; uint64_t nro_size; char nro_path[256];
    int nrr_count; int romfs_files; uint64_t romfs_bytes;
    uint64_t exefs_bytes;
    char message[768];
} Fc27Ident;
void fc27_classify(Fc27Ident *id);
int fc27_ident_tsv(const Fc27Ident *id, char *out, size_t cap);
int fc27_ident_read_tsv(const char *path, Fc27Ident *out);

// Os arquivos escolhidos (caminhos de leitura: no Android, /proc/self/fd/N do seletor). update e title_keys podem ser NULL.
typedef struct Fc27Inputs { const char *prod_keys, *title_keys, *base, *update; } Fc27Inputs;
int fc27_identify(const Fc27Inputs *in, Fc27Ident *out);

// ---------------------------------------------------------------------------------------------------------------------------
// Preparação: identifica, extrai o ExeFS e o NRO do renderizador para staging/, recompila cada módulo para staging/fx/<nome>.fx e grava o
// relatório da recompilação. A RomFS (~32 GB) não é copiada: o runtime a lê dos NSPs. progress(stage, done, total) a cada etapa/bloco;
// devolve não zero para cancelar. stage: 0 identificar, 1 extrair, 2 recompilar.
// Termina com a troca transacional (staging → current): *invalidated recebe quantos caches da build anterior foram apagados.
// Cancelado (cb devolveu não zero) ou falha: staging/ apagada, current/ intacta, -1 com o motivo.
typedef int (*Fc27Progress)(void *ctx, int stage, uint64_t done, uint64_t total);
int fc27_prepare(const Fc27Inputs *in, const char *root, Fc27Progress cb, void *ctx, Fc27Ident *id_out, int *invalidated);

// ---------------------------------------------------------------------------------------------------------------------------
// Instalação transacional em <root>: current/ (a que funciona), staging/ (a que está sendo feita), previous/ (só durante a troca)
typedef struct Fc27Space { uint64_t free_bytes, need_bytes, margin_bytes; } Fc27Space;
int fc27_space_check(const char *dir, uint64_t content, Fc27Space *out);
extern uint64_t fc27_test_free_bytes;   // testes: finge este espaço livre (0: o real)
int fc27_install_recover(const char *root, char *what, size_t cap);
int fc27_install_begin(const char *root);
int fc27_install_commit(const char *root, const Fc27Ident *id, int *invalidated);
int fc27_install_abort(const char *root);
int fc27_install_ready(const char *root, Fc27Ident *id_or_null);
int fc27_install_test_module(const uint8_t *nso, size_t n, const char *dir, char *report, size_t cap);
extern const char *const fc27_cache_dirs[];
int fc27_rm_tree(const char *path);
int fc27_write_file(const char *path, const void *p, size_t n);   // tmp + fsync + rename
int fc27_read_file(const char *path, uint8_t **p, size_t *n, size_t max);

// ---------------------------------------------------------------------------------------------------------------------------
long fc27_redact(const char *in, size_t n, const char *allow, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
