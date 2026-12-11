// Cabeçalhos dos módulos do Switch: NSO (rtld, main, subsdk*, sdk), NRO (carregado em tempo de execução por nn::ro) e NPDM.
// Formatos públicos (switchbrew: NSO, NRO, NPDM). LZ4: lz4.c; SHA-256: mbedTLS.
#include "fc27.h"
#include "fc27_err.h"

#include <mbedtls/sha256.h>
#include <stdlib.h>

void fc27_sha256(const void *p, size_t n, uint8_t out[32]) { mbedtls_sha256((const unsigned char *)p, n, out, 0); }

static _Thread_local char g_err[1536];
int fc27_fail(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(g_err, sizeof g_err, fmt, ap); va_end(ap);
    return -1;
}
const char *fc27_last_error(void) { return g_err; }

int fc27_nso_parse_header_only(const uint8_t *p, size_t n, Fc27Nso *o) {
    memset(o, 0, sizeof *o);
    if (n < 0x100) return fc27_fail("NSO truncado: %zu bytes, o cabeçalho tem 256", n);
    if (memcmp(p, "NSO0", 4)) return fc27_fail("não é um NSO (assinatura NSO0 ausente)");
    o->flags = fc27_rd32(p + 0x0C);
    for (int i = 0; i < 3; i++) {
        const uint8_t *s = p + 0x10 + 0x10 * i;
        o->seg[i].file_off = fc27_rd32(s); o->seg[i].mem_off = fc27_rd32(s + 4); o->seg[i].size = fc27_rd32(s + 8);
        o->seg[i].file_size = fc27_rd32(p + 0x60 + 4 * i);
        memcpy(o->hash[i], p + 0xA0 + 0x20 * i, 32);
    }
    o->bss_size = fc27_rd32(p + 0x3C);
    memcpy(o->build_id, p + 0x40, 32);
    fc27_hex(o->build_hex, o->build_id, 16);
    uint32_t noff = fc27_rd32(p + 0x1C), nlen = fc27_rd32(p + 0x2C);
    if (noff && nlen && (uint64_t)noff + nlen <= n) {
        size_t k = 0;
        for (uint32_t i = 0; i < nlen && k < sizeof o->name - 1; i++) { char c = (char)p[noff + i]; if (c >= 0x20 && c < 0x7f) o->name[k++] = c; }
    }
    return 0;
}

int fc27_nso_parse(const uint8_t *p, size_t n, Fc27Nso *o) {
    if (fc27_nso_parse_header_only(p, n, o)) return -1;
    // Os segmentos no arquivo precisam caber no arquivo, e na memória um após o outro sem sobrepor
    for (int i = 0; i < 3; i++) {
        uint32_t fs = (o->flags >> i) & 1 ? o->seg[i].file_size : o->seg[i].size;
        uint64_t end;
        if (!fc27_add_ok(o->seg[i].file_off, fs, &end) || end > n)
            return fc27_fail("NSO: o segmento %d (%u bytes em 0x%x) passa do fim do arquivo (%zu bytes)", i, fs, o->seg[i].file_off, n);
        if (i && o->seg[i].mem_off < (uint64_t)o->seg[i - 1].mem_off + o->seg[i - 1].size)
            return fc27_fail("NSO: o segmento %d sobrepõe o anterior na memória", i);
    }
    return 0;
}

// Para o diagnóstico de um segmento que não descomprime: a tabela de segmentos, os primeiros bytes do segmento no
// arquivo (bytes separados: não são identificadores) e o que os outros segmentos dão
static void nso_explain(const uint8_t *p, size_t n, const Fc27Nso *h, int bad, uint8_t *img, char *out, size_t cap) {
    size_t k = 0;
    k += (size_t)snprintf(out + k, cap - k, "[flags 0x%x; segmentos:", h->flags);
    for (int i = 0; i < 3 && k < cap; i++)
        k += (size_t)snprintf(out + k, cap - k, " %d=arq 0x%x+0x%x mem 0x%x+0x%x", i, h->seg[i].file_off, h->seg[i].file_size, h->seg[i].mem_off, h->seg[i].size);
    if (k < cap) k += (size_t)snprintf(out + k, cap - k, "; início:");
    const uint8_t *b = p + h->seg[bad].file_off;
    for (size_t i = 0; i < 24 && h->seg[bad].file_off + i < n && k < cap; i++) k += (size_t)snprintf(out + k, cap - k, " %02x", b[i]);
    for (int i = 0; i < 3 && k < cap; i++) {
        if (i == bad || !((h->flags >> i) & 1)) continue;
        Fc27Lz4Stop at = { 0, 0, "" };
        long got = fc27_lz4_decompress_at(p + h->seg[i].file_off, h->seg[i].file_size, img + h->seg[i].mem_off, h->seg[i].size, &at);
        k += (size_t)snprintf(out + k, cap - k, "; seg %d: %s", i, got == (long)h->seg[i].size ? "descomprime" : at.why);
    }
    if (k < cap) snprintf(out + k, cap - k, "]");
}

int fc27_module_load(const uint8_t *p, size_t n, const Fc27Nso *h, uint8_t **image, size_t *image_size) {
    uint64_t end = (uint64_t)h->seg[2].mem_off + h->seg[2].size, total;
    if (!fc27_add_ok(end, h->bss_size, &total) || total > (1ull << 32)) return fc27_fail("NSO: imagem de %llu bytes, grande demais", (unsigned long long)total);
    total = (total + 0xFFF) & ~0xFFFull;
    uint8_t *img = calloc(1, (size_t)total);
    if (!img) return fc27_fail("sem memória para a imagem de %llu bytes", (unsigned long long)total);
    static const char *const names[3] = { "text", "ro", "data" };
    for (int i = 0; i < 3; i++) {
        const Fc27Segment *s = &h->seg[i];
        uint8_t *dst = img + s->mem_off;
        if ((h->flags >> i) & 1) {
            Fc27Lz4Stop at = { 0, 0, "" };
            long got = fc27_lz4_decompress_at(p + s->file_off, s->file_size, dst, s->size, &at);
            if (got != (long)s->size) {
                char extra[700];
                nso_explain(p, n, h, i, img, extra, sizeof extra);
                free(img);
                return fc27_fail("NSO: o segmento %s não descomprime (LZ4: %s; entrada %zu de %u bytes em 0x%x, saída %zu de %u; arquivo de %zu bytes) %s",
                                 names[i], at.why, at.ip, s->file_size, s->file_off, at.op, s->size, n, extra);
            }
        } else {
            memcpy(dst, p + s->file_off, s->size);
        }
        if ((h->flags >> (3 + i)) & 1) {
            uint8_t d[32]; fc27_sha256(dst, s->size, d);
            if (memcmp(d, h->hash[i], 32)) { free(img); return fc27_fail("NSO: o SHA-256 do segmento %s não confere com o cabeçalho", names[i]); }
        }
    }
    *image = img; *image_size = (size_t)total;
    return 0;
}

int fc27_npdm_parse(const uint8_t *p, size_t n, Fc27Npdm *o) {
    memset(o, 0, sizeof *o);
    if (n < 0x80 || memcmp(p, "META", 4)) return fc27_fail("main.npdm inválido (assinatura META ausente)");
    o->flags = p[0x0C];
    o->main_prio = p[0x0E]; o->main_core = p[0x0F];
    o->main_thread_stack = fc27_rd32(p + 0x1C);
    size_t k = 0;
    for (int i = 0; i < 16 && p[0x20 + i]; i++) if (p[0x20 + i] >= 0x20 && p[0x20 + i] < 0x7f) o->name[k++] = (char)p[0x20 + i];
    uint32_t aci = fc27_rd32(p + 0x70), acisz = fc27_rd32(p + 0x74);
    if ((uint64_t)aci + 0x18 > n || acisz < 0x18 || memcmp(p + aci, "ACI0", 4)) return fc27_fail("main.npdm: seção ACI0 ausente ou fora do arquivo");
    o->program_id = fc27_rd64(p + aci + 0x10);
    return 0;
}

// NRO: cabeçalho NRO0 em +0x10; segmentos (offset, tamanho) em +0x20; bss em +0x38; build ID em +0x40. Não comprimido: o arquivo é a imagem.
int fc27_nro_parse_module(const uint8_t *p, size_t n, Fc27Nso *o) {
    memset(o, 0, sizeof *o);
    if (n < 0x80 || memcmp(p + 0x10, "NRO0", 4)) return fc27_fail("não é um NRO (assinatura NRO0 ausente em +0x10)");
    uint32_t size = fc27_rd32(p + 0x18);
    if (size > n) return fc27_fail("NRO truncado: o cabeçalho diz %u bytes, o arquivo tem %zu", size, n);
    for (int i = 0; i < 3; i++) {
        o->seg[i].mem_off = o->seg[i].file_off = fc27_rd32(p + 0x20 + 8 * i);
        o->seg[i].size = o->seg[i].file_size = fc27_rd32(p + 0x24 + 8 * i);
        uint64_t end;
        if (!fc27_add_ok(o->seg[i].file_off, o->seg[i].size, &end) || end > n) return fc27_fail("NRO: o segmento %d passa do fim do arquivo", i);
        if (i && o->seg[i].mem_off < (uint64_t)o->seg[i - 1].mem_off + o->seg[i - 1].size) return fc27_fail("NRO: o segmento %d sobrepõe o anterior", i);
    }
    o->bss_size = fc27_rd32(p + 0x38);
    memcpy(o->build_id, p + 0x40, 32);
    fc27_hex(o->build_hex, o->build_id, 16);
    o->is_nro = 1;
    return 0;
}

int fc27_nro_parse(const uint8_t *p, size_t n, Fc27Nro *o) {
    memset(o, 0, sizeof *o);
    if (n < 0x80 || memcmp(p + 0x10, "NRO0", 4)) return fc27_fail("não é um NRO (assinatura NRO0 ausente em +0x10)");
    o->size = fc27_rd32(p + 0x18);
    memcpy(o->build_id, p + 0x40, 32);
    fc27_hex(o->build_hex, o->build_id, 16);
    return 0;
}
