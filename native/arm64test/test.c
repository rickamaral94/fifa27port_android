// Executável ARM64 próprio para o autoteste do carregador (fc27_selftest_run). Compilado sem libc, como um módulo do Switch:
// usa SVCs do Horizon, lê a TLS por TPIDRRO_EL0, tem ponteiros que dependem de relocação, dados, bss e heap.
#include <stddef.h>
#include <stdint.h>

static inline uint64_t svc_tick(void) { register uint64_t x0 __asm__("x0"); __asm__ volatile("svc #0x1E" : "=r"(x0) :: "x1", "memory"); return x0; }
static inline void svc_log(const char *s, uint64_t n) {
    register uint64_t x0 __asm__("x0") = (uint64_t)s, x1 __asm__("x1") = n;
    __asm__ volatile("svc #0x27" : "+r"(x0), "+r"(x1) :: "memory");
}
static inline uint64_t svc_heap(uint64_t size, void **out) {
    register uint64_t x0 __asm__("x0"), x1 __asm__("x1") = size;
    __asm__ volatile("svc #0x1" : "=r"(x0), "+r"(x1) :: "memory");
    *out = (void *)x1; return x0;
}
static inline void svc_sleep(int64_t ns) { register int64_t x0 __asm__("x0") = ns; __asm__ volatile("svc #0xB" : "+r"(x0) :: "memory"); }
static inline void svc_unknown(void) { __asm__ volatile("svc #0x7F" ::: "x0", "memory"); }
static inline uint64_t tls(void) { uint64_t v; __asm__ volatile("mrs %0, tpidrro_el0" : "=r"(v)); return v; }

static uint64_t slen(const char *s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char *s) { svc_log(s, slen(s)); }

// Ponteiros em dados: cada um é uma relocação R_AARCH64_RELATIVE que o carregador precisa aplicar
static const char *const k_words[] = { "passe", "chute", "troca", "pausa" };
static int counter = 7;          // .data
uint32_t fc_zeros[256] __attribute__((used));   // .bss: precisa vir zerado (global: o compilador não pode supor zero)

static void hex(char *o, uint64_t v) { for (int i = 15; i >= 0; i--) { o[i] = "0123456789abcdef"[v & 15]; v >>= 4; } o[16] = 0; }

uint64_t fc_main(uint64_t variant) {
    char line[96];
    say("FC27-SELFTEST inicio");
    uint64_t sum = 0;
    for (int i = 0; i < 4; i++) { const char *w = k_words[i]; for (uint64_t j = 0; w[j]; j++) sum = sum * 31 + (uint8_t)w[j]; }
    for (int i = 0; i < 256; i++) if (((volatile uint32_t *)fc_zeros)[i]) { say("FALHA bss nao zerado"); return 1; }
    counter += 35;
    if (counter != 42) { say("FALHA .data"); return 1; }
    uint64_t t = tls();
    if (*(volatile uint64_t *)t != 0x464332375F544C53ull) { say("FALHA TLS"); return 1; }
    void *heap = 0;
    if (svc_heap(0x200000, &heap) || !heap) { say("FALHA heap"); return 1; }
    volatile uint8_t *h = heap; for (int i = 0; i < 0x200000; i += 4096) h[i] = (uint8_t)i;
    uint64_t a = svc_tick(); svc_sleep(2000000); uint64_t b = svc_tick();
    if (b <= a) { say("FALHA relogio"); return 1; }
    const char *p = "FC27-SELFTEST soma ";
    int k = 0; while (*p) line[k++] = *p++;
    hex(line + k, sum); k += 16; line[k] = 0;
    say(line);
    if (sum != 0x872d4cfe6e9a6270ull) { say("FALHA soma das palavras (relocacoes)"); return 1; }
    if (variant == 1) { say("FC27-SELFTEST pedindo um servico inexistente"); svc_unknown(); }
    say("FC27-SELFTEST ok");
    return 0;
}
