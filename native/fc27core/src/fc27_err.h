// Mensagem de erro thread-local do fc27core (fc27_last_error)
#ifndef FC27_ERR_H
#define FC27_ERR_H
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

int fc27_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // grava a mensagem e devolve -1

static inline uint32_t fc27_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint64_t fc27_rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline void fc27_hex(char *out, const uint8_t *p, size_t n) {
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[p[i] >> 4]; out[2 * i + 1] = d[p[i] & 15]; }
    out[2 * n] = 0;
}
// a + b sem estouro de 64 bits
static inline int fc27_add_ok(uint64_t a, uint64_t b, uint64_t *r) { if (a > UINT64_MAX - b) return 0; *r = a + b; return 1; }
#endif
