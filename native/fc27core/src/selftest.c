// Autoteste ARM64: um carregador mínimo que percorre, com um executável próprio (native/arm64test), as etapas que o runtime faz com o main do jogo:
//   NSO → segmentos LZ4 conferidos por SHA-256 → imagem com bss → MOD0 → relocações R_AARCH64_RELATIVE → reescrita de cada SVC e de cada leitura de
//   TPIDRRO_EL0 (a TLS do Horizon) para um trampolim próprio → proteções text R-X / ro R / data RW → execução nativa na CPU ARM64.
// Os serviços (SVCs) que o executável pede são atendidos aqui; o primeiro que não existe é registrado com o número e o endereço, como o diagnóstico
// do jogo registra o primeiro serviço ausente. Não é o host do Peanuts (que faz isso para o main do FC 27, com centenas de serviços): é a prova, no
// aparelho e no CI (qemu-aarch64), de que o caminho "código do Switch rodando direto em ARM64 com SVCs desviados" funciona neste processo.
#include "fc27.h"
#include "fc27_err.h"

#include <stdlib.h>
#include <time.h>

#if defined(__aarch64__)
#include <setjmp.h>
#include <sys/mman.h>

typedef struct Run {
    char *rep; size_t cap, len;
    jmp_buf exit_jmp;
    int exited, missing_svc; uint64_t missing_pc;
    uint8_t *heap; size_t heap_size;
    uint64_t svc_count, tick0;
    uint64_t *site_pc;   // endereço original de cada trampolim, para o relatório
} Run;
static _Thread_local Run *g_run;

static void rep(Run *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void rep(Run *r, const char *fmt, ...) {
    if (r->len >= r->cap) return;
    va_list ap; va_start(ap, fmt); int n = vsnprintf(r->rep + r->len, r->cap - r->len, fmt, ap); va_end(ap);
    if (n > 0) r->len += (size_t)n < r->cap - r->len ? (size_t)n : r->cap - r->len - 1;
}

static uint64_t ticks(void) {   // o relógio do Switch anda a 19,2 MHz
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec) * 192ull / 10000ull;
}

// Chamado pelo trampolim comum com os registradores x0..x15 do código do jogo salvos em regs[] (lidos e escritos aqui).
void fc27_svc_dispatch(uint64_t *regs, uint64_t svc) __attribute__((used, visibility("hidden")));
void fc27_svc_dispatch(uint64_t *regs, uint64_t svc) {
    Run *r = g_run; r->svc_count++;
    switch (svc) {
    case 0x01: {   // SetHeapSize(size) → x0 resultado, x1 endereço
        size_t sz = (size_t)regs[1];
        if (r->heap) { munmap(r->heap, r->heap_size); r->heap = NULL; }
        void *p = sz ? mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) : NULL;
        if (sz && p == MAP_FAILED) { regs[0] = 0xD001; return; }
        r->heap = p; r->heap_size = sz; regs[0] = 0; regs[1] = (uint64_t)(uintptr_t)p;
        rep(r, "svc SetHeapSize: %zu bytes\n", sz);
        return;
    }
    case 0x07:   // ExitProcess
        r->exited = 1; longjmp(r->exit_jmp, 1);
    case 0x0B: {   // SleepThread(ns)
        int64_t ns = (int64_t)regs[0];
        if (ns > 0) { struct timespec ts = { ns / 1000000000, ns % 1000000000 }; nanosleep(&ts, NULL); }
        return;
    }
    case 0x1E: regs[0] = ticks() - r->tick0; return;   // GetSystemTick
    case 0x26: rep(r, "svc Break(0x%llx)\n", (unsigned long long)regs[0]); r->missing_svc = 0x26; longjmp(r->exit_jmp, 2);
    case 0x27: {   // OutputDebugString(ptr, len)
        const char *s = (const char *)(uintptr_t)regs[0]; size_t n = (size_t)regs[1];
        if (n > 512) n = 512;
        rep(r, "guest: %.*s\n", (int)n, s); regs[0] = 0;
        return;
    }
    default:
        r->missing_svc = (int)svc; rep(r, "primeiro serviço ausente: svc 0x%02llx\n", (unsigned long long)svc);
        longjmp(r->exit_jmp, 3);
    }
}

// O trampolim comum: x16 = número do SVC. Salva o que o código do jogo espera intacto depois de um SVC e que o C do despacho pode mudar:
// x0..x15, x18, x30, os flags NZCV (o código compara antes do SVC e desvia depois), FPSR, FPCR e os vetores q0..q7 e q16..q31.
// x19..x28, x29 e q8..q15 (a metade baixa) são preservados pela ABI do C. O trampolim de cada local já salvou x16, x17, x29 e x30.
__asm__(
    ".text\n.balign 16\n.globl fc27_svc_common\n.hidden fc27_svc_common\n.type fc27_svc_common,%function\nfc27_svc_common:\n"
    "  sub sp, sp, #560\n"
    "  stp x0, x1, [sp, #0]\n  stp x2, x3, [sp, #16]\n  stp x4, x5, [sp, #32]\n  stp x6, x7, [sp, #48]\n"
    "  stp x8, x9, [sp, #64]\n  stp x10, x11, [sp, #80]\n  stp x12, x13, [sp, #96]\n  stp x14, x15, [sp, #112]\n  stp x18, x30, [sp, #128]\n"
    "  mrs x2, nzcv\n  mrs x3, fpsr\n  stp x2, x3, [sp, #144]\n  mrs x2, fpcr\n  str x2, [sp, #160]\n"
    "  stp q0, q1, [sp, #176]\n  stp q2, q3, [sp, #208]\n  stp q4, q5, [sp, #240]\n  stp q6, q7, [sp, #272]\n"
    "  stp q16, q17, [sp, #304]\n  stp q18, q19, [sp, #336]\n  stp q20, q21, [sp, #368]\n  stp q22, q23, [sp, #400]\n"
    "  stp q24, q25, [sp, #432]\n  stp q26, q27, [sp, #464]\n  stp q28, q29, [sp, #496]\n  stp q30, q31, [sp, #528]\n"
    "  mov x0, sp\n  mov x1, x16\n  bl fc27_svc_dispatch\n"
    "  ldp q0, q1, [sp, #176]\n  ldp q2, q3, [sp, #208]\n  ldp q4, q5, [sp, #240]\n  ldp q6, q7, [sp, #272]\n"
    "  ldp q16, q17, [sp, #304]\n  ldp q18, q19, [sp, #336]\n  ldp q20, q21, [sp, #368]\n  ldp q22, q23, [sp, #400]\n"
    "  ldp q24, q25, [sp, #432]\n  ldp q26, q27, [sp, #464]\n  ldp q28, q29, [sp, #496]\n  ldp q30, q31, [sp, #528]\n"
    "  ldr x2, [sp, #160]\n  msr fpcr, x2\n  ldp x2, x3, [sp, #144]\n  msr nzcv, x2\n  msr fpsr, x3\n"
    "  ldp x0, x1, [sp, #0]\n  ldp x2, x3, [sp, #16]\n  ldp x4, x5, [sp, #32]\n  ldp x6, x7, [sp, #48]\n"
    "  ldp x8, x9, [sp, #64]\n  ldp x10, x11, [sp, #80]\n  ldp x12, x13, [sp, #96]\n  ldp x14, x15, [sp, #112]\n  ldp x18, x30, [sp, #128]\n"
    "  add sp, sp, #560\n  ret\n"
    ".size fc27_svc_common, .-fc27_svc_common\n");
extern void fc27_svc_common(void);

static uint32_t enc_b(uint64_t from, uint64_t to) { return 0x14000000u | (uint32_t)(((int64_t)(to - from) >> 2) & 0x3FFFFFF); }
static uint32_t enc_ldr_lit(int rt, uint64_t from, uint64_t to) { return 0x58000000u | ((uint32_t)(((int64_t)(to - from) >> 2) & 0x7FFFF) << 5) | (uint32_t)rt; }

enum { TRAMP_SVC = 12, TRAMP_TLS = 4 };   // palavras de 32 bits por trampolim (com o literal de 64 bits alinhado)

int fc27_selftest_run(const uint8_t *nso, size_t n, int variant, char *report, size_t cap) {
    Run run; memset(&run, 0, sizeof run); run.rep = report; run.cap = cap; report[0] = 0;
    Fc27Nso h;
    if (fc27_nso_parse(nso, n, &h)) { rep(&run, "etapa nso: %s\n", fc27_last_error()); return -1; }
    rep(&run, "módulo %s, build %s, flags 0x%x\n", h.name[0] ? h.name : "(sem nome)", h.build_hex, h.flags);
    uint8_t *img; size_t isz;
    if (fc27_nso_load(nso, n, &h, &img, &isz)) { rep(&run, "etapa segmentos: %s\n", fc27_last_error()); return -1; }
    rep(&run, "segmentos LZ4 + SHA-256 conferidos: text %u, ro %u, data %u, bss %u bytes\n", h.seg[0].size, h.seg[1].size, h.seg[2].size, h.bss_size);
    // contar os locais a reescrever no text
    size_t nsvc = 0, ntls = 0;
    for (size_t off = 0; off + 4 <= h.seg[0].size; off += 4) {
        uint32_t w = fc27_rd32(img + off);
        if ((w & 0xFFE0001Fu) == 0xD4000001u) nsvc++;
        else if ((w & 0xFFFFFFE0u) == 0xD53BD060u && (w & 31) != 31) ntls++;
    }
    size_t tsz = ((nsvc * TRAMP_SVC + ntls * TRAMP_TLS) * 4 + 16 + 0xFFF) & ~(size_t)0xFFF;
    uint8_t *map = mmap(NULL, isz + tsz + 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (map == MAP_FAILED) { free(img); rep(&run, "etapa mapa: mmap de %zu bytes falhou\n", isz + tsz); return -1; }
    uint8_t *base = map, *tr = map + isz, *tls = map + isz + tsz;
    memcpy(base, img, isz); free(img);
    memset(tls, 0, 0x1000); { uint64_t magic = 0x464332375F544C53ull; memcpy(tls, &magic, 8); }   // "SLT_72CF": a TLS que o executável confere
    uint64_t B = (uint64_t)(uintptr_t)base;
    // MOD0: text+4 aponta para ele
    uint32_t mod0 = fc27_rd32(base + 4);
    if ((uint64_t)mod0 + 0x1C > isz || memcmp(base + mod0, "MOD0", 4)) { munmap(map, isz + tsz + 0x1000); rep(&run, "etapa mod0: cabeçalho MOD0 ausente\n"); return -1; }
    int32_t dyn_rel; memcpy(&dyn_rel, base + mod0 + 4, 4);
    int32_t bss_s, bss_e; memcpy(&bss_s, base + mod0 + 8, 4); memcpy(&bss_e, base + mod0 + 12, 4);
    uint64_t dyn = mod0 + (int64_t)dyn_rel, rela = 0, relasz = 0, relaent = 24;
    for (uint64_t d = dyn; d + 16 <= isz; d += 16) {
        uint64_t tag = fc27_rd64(base + d), val = fc27_rd64(base + d + 8);
        if (!tag) break;
        if (tag == 7) rela = val; else if (tag == 8) relasz = val; else if (tag == 9) relaent = val;
    }
    size_t nrel = 0;
    for (uint64_t r = rela; relaent == 24 && r + 24 <= rela + relasz && r + 24 <= isz; r += 24) {
        uint64_t off = fc27_rd64(base + r), info = fc27_rd64(base + r + 8); int64_t add; memcpy(&add, base + r + 16, 8);
        if ((uint32_t)info != 1027) { munmap(map, isz + tsz + 0x1000); rep(&run, "etapa relocação: tipo %u não suportado em +0x%llx\n", (uint32_t)info, (unsigned long long)off); return -1; }
        if (off + 8 > isz) { munmap(map, isz + tsz + 0x1000); rep(&run, "etapa relocação: alvo fora da imagem\n"); return -1; }
        uint64_t v = B + (uint64_t)add; memcpy(base + off, &v, 8); nrel++;
    }
    rep(&run, "MOD0 em +0x%x, %zu relocações R_AARCH64_RELATIVE, bss %d..%d\n", mod0, nrel, bss_s, bss_e);
    // reescrita: cada SVC e cada MRS TPIDRRO_EL0 vira um B para o seu trampolim
    uint32_t *t = (uint32_t *)tr; size_t k = 0;
    for (size_t off = 0; off + 4 <= h.seg[0].size; off += 4) {
        uint32_t w = fc27_rd32(base + off); uint64_t site = B + off;
        if ((w & 0xFFE0001Fu) == 0xD4000001u) {
            uint32_t imm = (w >> 5) & 0xFFFF;
            uint32_t *T = t + k; uint64_t ta = (uint64_t)(uintptr_t)T;
            T[0] = 0xA9BF47F0u;                       // stp x16, x17, [sp, #-16]!
            T[1] = 0xA9BF7BFDu;                       // stp x29, x30, [sp, #-16]!
            T[2] = 0xD2800000u | (imm << 5) | 16;     // movz x16, #imm
            T[3] = enc_ldr_lit(17, ta + 12, ta + 40); // ldr x17, =fc27_svc_common
            T[4] = 0xD63F0220u;                       // blr x17
            T[5] = 0xA8C17BFDu;                       // ldp x29, x30, [sp], #16
            T[6] = 0xA8C147F0u;                       // ldp x16, x17, [sp], #16
            T[7] = enc_b(ta + 28, site + 4);          // b <depois do svc>
            T[8] = 0xD503201Fu; T[9] = 0xD503201Fu;   // nop (alinha o literal em +40)
            uint64_t c = (uint64_t)(uintptr_t)&fc27_svc_common; memcpy(&T[10], &c, 8);
            uint32_t bw = enc_b(site, ta); memcpy(base + off, &bw, 4);
            k += TRAMP_SVC;
        } else if ((w & 0xFFFFFFE0u) == 0xD53BD060u && (w & 31) != 31) {
            uint32_t *T = t + k; uint64_t ta = (uint64_t)(uintptr_t)T;
            T[0] = enc_ldr_lit((int)(w & 31), ta, ta + 8);   // ldr xN, =tls
            T[1] = enc_b(ta + 4, site + 4);
            uint64_t tp = (uint64_t)(uintptr_t)tls; memcpy(&T[2], &tp, 8);
            uint32_t bw = enc_b(site, ta); memcpy(base + off, &bw, 4);
            k += TRAMP_TLS;
        }
    }
    rep(&run, "reescrita: %zu SVC e %zu leituras de TPIDRRO_EL0 desviadas para trampolins\n", nsvc, ntls);
    __builtin___clear_cache((char *)base, (char *)base + h.seg[0].size);
    __builtin___clear_cache((char *)tr, (char *)tr + tsz);
    size_t text_end = (h.seg[0].size + 0xFFF) & ~(size_t)0xFFF, ro_end = (((size_t)h.seg[1].mem_off + h.seg[1].size) + 0xFFF) & ~(size_t)0xFFF;
    if (mprotect(base, text_end, PROT_READ | PROT_EXEC) || mprotect(base + text_end, ro_end - text_end, PROT_READ) ||
        mprotect(tr, tsz, PROT_READ | PROT_EXEC)) {
        munmap(map, isz + tsz + 0x1000); rep(&run, "etapa proteção: mprotect falhou (o sistema não deixa executar memória anônima?)\n"); return -1;
    }
    rep(&run, "proteções: text R-X, ro R, data+bss RW; executando a entrada em +0x0\n");
    g_run = &run; run.tick0 = ticks();
    typedef uint64_t (*Entry)(uint64_t, uint64_t);
    Entry e = (Entry)(uintptr_t)B;
    int how = setjmp(run.exit_jmp);
    if (!how) { e((uint64_t)variant, 0xF000); rep(&run, "a entrada voltou sem ExitProcess\n"); }
    g_run = NULL;
    if (run.heap) munmap(run.heap, run.heap_size);
    munmap(map, isz + tsz + 0x1000);
    rep(&run, "fim: %s, %llu SVCs atendidos\n", how == 1 ? "ExitProcess" : how == 3 ? "parou no serviço ausente" : how == 2 ? "Break" : "retorno",
        (unsigned long long)run.svc_count);
    if (how == 1) return 0;
    if (how == 3) return 1;   // o serviço ausente foi registrado
    return -1;
}
#else
int fc27_selftest_run(const uint8_t *nso, size_t n, int variant, char *report, size_t cap) {
    snprintf(report, cap, "o autoteste ARM64 executa código ARM64: este binário não é aarch64\n");
    return -1;
}
#endif
