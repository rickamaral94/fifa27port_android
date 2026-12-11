// Recompilação AOT de um módulo do Switch (NSO ou NRO) para .fx: ver include/fx.h para o que é reescrito e porquê.
// Escrito para este projeto. As codificações A64 usadas são as do manual de arquitetura da Arm (B, BL, LDR literal, STP/LDP, MRS/MSR).
#include "fc27.h"
#include "fc27_err.h"
#include "fx.h"

int fc27_recomp_force_traps;   // testes: 1 todos os sites por trap, 2 um sim um não

#include <stdlib.h>

#define REACH        (128u << 20)            // alcance de B/BL
#define REACH_MARGIN (1u << 20)

// ---- codificações A64 ---------------------------------------------------------------------------------------------------------
static uint32_t enc_b(uint64_t from, uint64_t to)  { return 0x14000000u | (uint32_t)(((int64_t)(to - from) >> 2) & 0x3FFFFFF); }
static uint32_t enc_bl(uint64_t from, uint64_t to) { return 0x94000000u | (uint32_t)(((int64_t)(to - from) >> 2) & 0x3FFFFFF); }
static uint32_t enc_ldr_lit(int rt, uint64_t from, uint64_t to) { return 0x58000000u | (uint32_t)((((int64_t)(to - from) >> 2) & 0x7FFFF) << 5) | rt; }
static uint32_t enc_stp_pre(int t1, int t2, int rn, int imm) { return 0xA9800000u | ((uint32_t)((imm / 8) & 0x7F) << 15) | (t2 << 10) | (rn << 5) | t1; }
static uint32_t enc_ldp_post(int t1, int t2, int rn, int imm) { return 0xA8C00000u | ((uint32_t)((imm / 8) & 0x7F) << 15) | (t2 << 10) | (rn << 5) | t1; }
static uint32_t enc_str_pre(int rt, int rn, int imm) { return 0xF8000C00u | ((uint32_t)(imm & 0x1FF) << 12) | (rn << 5) | rt; }
static uint32_t enc_ldr_uoff(int rt, int rn, unsigned imm) { return 0xF9400000u | ((imm / 8) << 10) | (rn << 5) | rt; }
static uint32_t enc_str_uoff(int rt, int rn, unsigned imm) { return 0xF9000000u | ((imm / 8) << 10) | (rn << 5) | rt; }
static uint32_t enc_movz_w(int rd, unsigned imm16) { return 0x52800000u | ((imm16 & 0xFFFF) << 5) | rd; }
#define BR_X17   (0xD61F0000u | (17 << 5))
#define NOP      0xD503201Fu
#define MRS_TPIDR(rt) (0xD53BD040u | (rt))
#define BRK(imm) (0xD4200000u | ((uint32_t)(imm) << 5))

// ---- classificação ------------------------------------------------------------------------------------------------------------
static int classify(uint32_t w, int *reg, unsigned *imm) {
    if ((w & 0xFFE0001Fu) == 0xD4000001u) { *imm = (w >> 5) & 0xFFFF; *reg = 0; return FX_SITE_SVC; }
    if ((w & 0xFFFFFFE0u) == 0xD53BD060u) { *reg = w & 31; return FX_SITE_TLSRO; }       // mrs xN, tpidrro_el0
    if ((w & 0xFFFFFFE0u) == 0xD53BD040u) { *reg = w & 31; return FX_SITE_UTLS_READ; }   // mrs xN, tpidr_el0
    if ((w & 0xFFFFFFE0u) == 0xD51BD040u) { *reg = w & 31; return FX_SITE_UTLS_WRITE; }  // msr tpidr_el0, xN
    return 0;
}
static int stub_words(int kind) {
    switch (kind) {
    case FX_SITE_SVC: return 5;          // stp x16,x30,[sp,#-16]!; movz w16,#n; bl entry; ldp x16,x30,[sp],#16; b back
    case FX_SITE_TLSRO: return 3;        // mrs xN,tpidr_el0; ldr xN,[xN,#slot]; b back
    case FX_SITE_UTLS_READ: return 4;    // + ldr xN,[xN,#ctx+utls]
    case FX_SITE_UTLS_WRITE: return 6;   // stp x16,x17; mrs s; ldr s; str xN,[s,#..]; ldp; b back
    }
    return 0;
}

typedef struct Site { uint32_t off; uint8_t kind, reg; uint16_t imm; uint8_t where; } Site;   // where: 1 pre, 2 post, 3 trap
typedef struct Buf { uint8_t *p; size_t n, cap; int oom; } Buf;
static void put(Buf *b, const void *p, size_t n) {
    if (b->oom) return;
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + n) c *= 2;
        uint8_t *q = realloc(b->p, c);
        if (!q) { b->oom = 1; return; }
        b->p = q; b->cap = c;
    }
    memcpy(b->p + b->n, p, n); b->n += n;
}
static void put32(uint8_t *p, uint32_t w) { memcpy(p, &w, 4); }
static uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }

// Escreve os stubs de uma ilha. base: endereço (relativo à imagem) do início da ilha; island: o buffer da ilha.
static void emit_stub(uint8_t *island, uint64_t ibase, uint64_t *at, const Site *s, uint64_t site_addr) {
    uint64_t a = *at;
    uint32_t w[6]; int k = 0;
    int n = s->reg;
    switch (s->kind) {
    case FX_SITE_SVC:
        w[k++] = enc_stp_pre(16, 30, 31, -16);
        w[k++] = enc_movz_w(16, s->imm);
        w[k++] = enc_bl(a + 8, ibase);                         // svc_entry no início da ilha
        w[k++] = enc_ldp_post(16, 30, 31, 16);
        w[k++] = enc_b(a + 16, site_addr + 4);
        break;
    case FX_SITE_TLSRO:
        if (n == 31) { w[k++] = NOP; w[k++] = NOP; }            // destino xzr: nada a fazer
        else { w[k++] = MRS_TPIDR(n); w[k++] = enc_ldr_uoff(n, n, FX_TLS_SLOT_OFF); }
        w[k++] = enc_b(a + 8, site_addr + 4);
        break;
    case FX_SITE_UTLS_READ:
        if (n == 31) { w[k++] = NOP; w[k++] = NOP; w[k++] = NOP; }
        else { w[k++] = MRS_TPIDR(n); w[k++] = enc_ldr_uoff(n, n, FX_TLS_SLOT_OFF); w[k++] = enc_ldr_uoff(n, n, FX_CTX_OFF + FX_CTX_UTLS); }
        w[k++] = enc_b(a + 12, site_addr + 4);
        break;
    case FX_SITE_UTLS_WRITE: {
        int t = n == 16 ? 17 : 16;                              // registrador de rascunho diferente do valor
        w[k++] = enc_stp_pre(16, 17, 31, -16);
        w[k++] = MRS_TPIDR(t);
        w[k++] = enc_ldr_uoff(t, t, FX_TLS_SLOT_OFF);
        w[k++] = enc_str_uoff(n, t, FX_CTX_OFF + FX_CTX_UTLS); // n == 31 grava xzr: o guest zerou o TPIDR_EL0
        w[k++] = enc_ldp_post(16, 17, 31, 16);
        w[k++] = enc_b(a + 20, site_addr + 4);
        break;
    }
    }
    for (int i = 0; i < k; i++) put32(island + (a - ibase) + 4 * i, w[i]);
    *at = a + 4 * (uint64_t)k;
}

static void island_header(uint8_t *island, uint64_t ibase) {
    put32(island + 0, enc_str_pre(17, 31, -16));
    put32(island + 4, enc_ldr_lit(17, ibase + 4, ibase + FX_ISLAND_LIT));
    put32(island + 8, BR_X17);
    put32(island + 12, NOP);
    memset(island + FX_ISLAND_LIT, 0, 8);                       // o carregador grava &fc27_svc_common aqui
}

static size_t rep_add(char *r, size_t cap, size_t at, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static size_t rep_add(char *r, size_t cap, size_t at, const char *fmt, ...) {
    if (!r || at >= cap) return at;
    va_list ap; va_start(ap, fmt);
    int k = vsnprintf(r + at, cap - at, fmt, ap);
    va_end(ap);
    return k < 0 ? at : (at + (size_t)k < cap ? at + (size_t)k : cap - 1);
}

int fc27_recomp_mem(const uint8_t *src, size_t n, const char *name, uint8_t **out, size_t *out_size, char *report, size_t cap) {
    Fc27Nso h;
    int nro = n >= 0x14 && !memcmp(src + 0x10, "NRO0", 4);
    if (nro ? fc27_nro_parse_module(src, n, &h) : fc27_nso_parse(src, n, &h)) return -1;
    uint8_t *img; size_t img_size;
    if (fc27_module_load(src, n, &h, &img, &img_size)) return -1;
    uint32_t text_off = h.seg[0].mem_off, text_size = h.seg[0].size;
    if (text_off != 0 || (text_size & 3)) { free(img); return fc27_fail("%s: o texto começa em 0x%x (esperado 0) ou não é múltiplo de 4", name, text_off); }
    uint64_t data_end = (uint64_t)h.seg[2].mem_off + h.seg[2].size;
    uint64_t module_size = align_up(data_end + h.bss_size, FX_PAGE);

    // 1) os sites
    size_t nsites = 0, scap = 1024;
    Site *sites = malloc(scap * sizeof *sites);
    FxHeader fx; memset(&fx, 0, sizeof fx);
    uint32_t sysreg_other = 0;
    for (uint32_t off = 0; off + 4 <= text_size; off += 4) {
        uint32_t w; memcpy(&w, img + off, 4);
        int reg; unsigned imm = 0;
        int kind = classify(w, &reg, &imm);
        if (!kind) {
            if ((w & 0xFFFFFFE0u) == 0xD53BE020u) {             // mrs xN, cntpct_el0 → cntvct_el0, no lugar
                put32(img + off, 0xD53BE040u | (w & 31)); fx.n_cntpct++;
            } else if ((w & 0xFFD00000u) == 0xD5100000u) {     // outro MRS/MSR de registrador de sistema (contado para o relatório)
                sysreg_other++;
            }
            continue;
        }
        if (nsites == scap) { Site *q = realloc(sites, (scap *= 2) * sizeof *sites); if (!q) { free(sites); free(img); return fc27_fail("sem memória"); } sites = q; }
        sites[nsites++] = (Site){ off, (uint8_t)kind, (uint8_t)reg, (uint16_t)imm, 0 };
        switch (kind) {
        case FX_SITE_SVC: fx.n_svc++; if (imm < 128) fx.svc_used[imm / 8] |= (uint8_t)(1u << (imm % 8)); break;
        case FX_SITE_TLSRO: fx.n_tlsro++; break;
        case FX_SITE_UTLS_READ: fx.n_utls_read++; break;
        case FX_SITE_UTLS_WRITE: fx.n_utls_write++; break;
        }
    }
    // 2) ilhas: a anterior pega quem ela alcança; a posterior, o resto que ela alcança; sem nenhuma, trap
    uint64_t pre_bytes = FX_ISLAND_HDR, post_bytes = FX_ISLAND_HDR;
    for (size_t i = 0; i < nsites; i++) pre_bytes += 4 * (uint64_t)stub_words(sites[i].kind);
    uint64_t pre_max = align_up(pre_bytes, FX_PAGE);            // limite superior do tamanho da ilha anterior
    pre_bytes = FX_ISLAND_HDR;
    for (size_t i = 0; i < nsites; i++) {
        uint64_t sz = 4 * (uint64_t)stub_words(sites[i].kind);
        // distância máxima de um stub da ilha anterior até o site: do início da ilha (pre_max) até o site
        if (fc27_recomp_force_traps && (fc27_recomp_force_traps == 1 || (i & 1))) { sites[i].where = 3; fx.n_trap++; }
        else if (pre_max + sites[i].off + 4 < REACH - REACH_MARGIN) { sites[i].where = 1; pre_bytes += sz; fx.n_pre++; }
        else if ((module_size - sites[i].off) + post_bytes + sz < REACH - REACH_MARGIN) { sites[i].where = 2; post_bytes += sz; fx.n_post++; }
        else { sites[i].where = 3; fx.n_trap++; }
    }
    uint64_t pre_size = align_up(pre_bytes, FX_PAGE), post_size = align_up(post_bytes, FX_PAGE);
    if (pre_size > pre_max) pre_size = pre_max;
    uint8_t *pre = calloc(1, pre_size), *post = calloc(1, post_size);
    FxTrap *traps = fx.n_trap ? calloc(fx.n_trap, sizeof *traps) : NULL;
    if (!pre || !post || (fx.n_trap && !traps)) { free(pre); free(post); free(traps); free(sites); free(img); return fc27_fail("sem memória para as ilhas"); }
    uint64_t pre_base = 0, mod_base = pre_size, post_base = pre_size + module_size;
    island_header(pre, pre_base); island_header(post, post_base);
    uint64_t pa = pre_base + FX_ISLAND_HDR, qa = post_base + FX_ISLAND_HDR;
    uint32_t nt = 0;
    for (size_t i = 0; i < nsites; i++) {
        Site *s = &sites[i];
        uint64_t site_addr = mod_base + s->off;
        if (s->where == 1) { put32(img + s->off, enc_b(site_addr, pa)); emit_stub(pre, pre_base, &pa, s, site_addr); }
        else if (s->where == 2) { put32(img + s->off, enc_b(site_addr, qa)); emit_stub(post, post_base, &qa, s, site_addr); }
        else { put32(img + s->off, BRK(FX_BRK_TRAP)); traps[nt++] = (FxTrap){ s->off, s->kind, s->reg, s->imm }; }
    }
    // os stubs não podem ter passado do alcance calculado
    if (pa > pre_base + pre_size || qa > post_base + post_size) { free(pre); free(post); free(traps); free(sites); free(img); return fc27_fail("%s: ilha maior que o previsto", name); }

    // 3) o arquivo
    memcpy(fx.magic, FX_MAGIC, 8);
    fx.version = FX_VERSION; fx.header_size = sizeof fx;
    snprintf(fx.name, sizeof fx.name, "%s", name);
    memcpy(fx.build_id, h.build_id, 32);
    fc27_sha256(src, n, fx.source_sha256);
    fx.kind = nro;
    fx.pre_size = pre_size; fx.module_size = module_size; fx.post_size = post_size;
    fx.image_size = pre_size + module_size + post_size;
    fx.text_off = 0; fx.text_size = text_size;
    fx.ro_off = h.seg[1].mem_off; fx.ro_size = h.seg[1].size;
    fx.data_off = h.seg[2].mem_off; fx.data_size = h.seg[2].size;
    fx.bss_size = module_size - data_end;   // inclui o arredondamento até a página
    fx.file_pre_off = sizeof fx;
    fx.file_module_off = fx.file_pre_off + pre_size;
    fx.file_module_len = data_end;
    fx.file_post_off = fx.file_module_off + align_up(data_end, 16);
    fx.trap_off = fx.file_post_off + post_size;
    fx.trap_count = nt;
    fx.n_sysreg_other = sysreg_other; fx.n_words = text_size / 4;

    Buf b = {0};
    put(&b, &fx, sizeof fx);
    put(&b, pre, pre_size);
    put(&b, img, data_end);
    static const uint8_t zero[16];
    put(&b, zero, align_up(data_end, 16) - data_end);
    put(&b, post, post_size);
    if (nt) put(&b, traps, nt * sizeof *traps);
    free(pre); free(post); free(traps); free(sites); free(img);
    if (b.oom) { free(b.p); return fc27_fail("sem memória para o .fx de %s", name); }

    size_t at = 0;
    at = rep_add(report, cap, at, "%s: %s build %s, texto %u KB, ro %u KB, data %u KB, bss %llu KB\n", name, nro ? "NRO" : "NSO", h.build_hex,
                 text_size >> 10, fx.ro_size >> 10, fx.data_size >> 10, (unsigned long long)(fx.bss_size >> 10));
    at = rep_add(report, cap, at, "  reescritos: %u svc, %u tpidrro, %u leituras e %u escritas de tpidr_el0, %u cntpct; %u outros MRS/MSR intocados\n",
                 fx.n_svc, fx.n_tlsro, fx.n_utls_read, fx.n_utls_write, fx.n_cntpct, sysreg_other);
    at = rep_add(report, cap, at, "  stubs: %u na ilha anterior (%llu KB), %u na posterior (%llu KB), %u por trap\n", fx.n_pre,
                 (unsigned long long)(pre_size >> 10), fx.n_post, (unsigned long long)(post_size >> 10), fx.n_trap);
    if (fx.n_svc) {
        at = rep_add(report, cap, at, "  svcs usados:");
        for (int i = 0; i < 128; i++) if (fx.svc_used[i / 8] & (1u << (i % 8))) at = rep_add(report, cap, at, " %02x", i);
        at = rep_add(report, cap, at, "\n");
    }
    *out = b.p; *out_size = b.n;
    return 0;
}

int fc27_recomp(const uint8_t *src, size_t n, const char *name, const char *out_path, char *report, size_t cap) {
    uint8_t *o; size_t on;
    if (fc27_recomp_mem(src, n, name, &o, &on, report, cap)) return -1;
    int r = fc27_write_file(out_path, o, on);
    free(o);
    return r;
}
