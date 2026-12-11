// .fx: um módulo do Switch (NSO ou NRO) recompilado AOT para rodar nativo no ARM64 do Android pelo runtime do FC 27 Amaral.
//
// O Switch 1 é AArch64 como o Snapdragon, então a recompilação não traduz instruções: ela reescreve só as que dependem do Horizon:
//   svc #n                  → desvio para um stub que chama o kernel HLE do runtime (fc27_svc_common)
//   mrs xN, tpidrro_el0     → stub que lê a região TLS do guest (no Horizon o kernel aponta TPIDRRO_EL0 para ela)
//   mrs/msr tpidr_el0       → stub com o TLS de usuário do guest (no Android TPIDR_EL0 é o TLS do bionic e não pode mudar)
//   mrs xN, cntpct_el0      → mrs xN, cntvct_el0 no lugar (o Linux não deixa ler o contador físico; os dois andam juntos)
// O resto do código roda como está. Os stubs ficam em duas ilhas, uma antes e outra depois do módulo, porque um B alcança ±128 MB e o
// texto do main do FC 27 tem ~186 MB. Um site que nenhuma ilha alcança vira BRK #FX_BRK_TRAP e entra na tabela de traps: o runtime emula
// a instrução no handler de SIGTRAP (lento, mas correto).
//
// Layout na memória (relativo à base B da imagem):
//   [ilha anterior: pre_size]  [módulo: texto, ro, data, bss (module_size)]  [ilha posterior: post_size]
// Cada ilha começa com o cabeçalho de stub FX_ISLAND_HDR (svc_entry + literal que o carregador preenche com fc27_svc_common).
#ifndef FC27_FX_H
#define FC27_FX_H
#include <stdint.h>

#define FX_MAGIC          "FC27FX01"
#define FX_VERSION        1
#define FX_PAGE           0x4000u           // páginas de 16 KB (o Android aceita 4 KB e 16 KB; 16 KB cobre os dois)
#define FX_BRK_TRAP       0xF27u            // imediato do BRK dos sites sem ilha
#define FX_BRK_SVCRET     0xF28u            // imediato do BRK de volta de um svc emulado por trap

// Contrato com o runtime (rt/src/entry.S): TPIDR_EL0 do host aponta o TCB do bionic; o slot TLS_SLOT_APP (2) guarda o endereço da região
// TLS do guest (0x200 bytes, o buffer de IPC no início); o contexto da thread vem logo depois.
#define FX_TLS_SLOT_OFF   16                // TLS_SLOT_APP * 8
#define FX_GUEST_TLS_SIZE 0x200
#define FX_CTX_OFF        0x200             // contexto = região TLS + 0x200
#define FX_CTX_UTLS       0x118             // TPIDR_EL0 do guest, relativo ao contexto

// Cabeçalho de ilha: svc_entry (str x17,[sp,#-16]!; ldr x17,lit; br x17; nop) + literal de 8 bytes
#define FX_ISLAND_HDR     24
#define FX_ISLAND_LIT     16

enum { FX_SITE_SVC = 1, FX_SITE_TLSRO = 2, FX_SITE_UTLS_READ = 3, FX_SITE_UTLS_WRITE = 4 };

typedef struct FxTrap { uint32_t text_off; uint8_t kind, reg; uint16_t imm; } FxTrap;

typedef struct FxHeader {
    char magic[8];
    uint32_t version, header_size;
    char name[32];                 // main, sdk, rtld, subsdk0…, ou o nome do NRO
    uint8_t build_id[32];
    uint8_t source_sha256[32];     // SHA-256 do arquivo NSO/NRO de origem
    uint32_t kind;                 // 0 NSO, 1 NRO
    uint32_t flags;
    uint64_t image_size;           // pre + module + post (alinhado a FX_PAGE)
    uint64_t pre_size, module_size, post_size;
    uint32_t text_off, text_size, ro_off, ro_size, data_off, data_size;   // relativos ao início do módulo
    uint64_t bss_size;
    uint64_t file_pre_off, file_module_off, file_post_off;  // onde estão no arquivo (o módulo até o fim do data; o bss não é gravado)
    uint64_t file_module_len;
    uint64_t trap_off; uint32_t trap_count, reserved0;
    // estatísticas da reescrita
    uint32_t n_svc, n_tlsro, n_utls_read, n_utls_write, n_cntpct;
    uint32_t n_pre, n_post, n_trap;
    uint32_t n_sysreg_other, n_words;
    uint8_t  svc_used[128 / 8];   // bitmap dos números de svc que o código usa
    uint8_t  reserved[64];
} FxHeader;

#endif
