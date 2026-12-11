// Descompressor de blocos LZ4 (formato de bloco público, sem frame), o que os segmentos de NSO usam. Escrito para este projeto.
#include "fc27.h"

long fc27_lz4_decompress(const uint8_t *src, size_t slen, uint8_t *dst, size_t dlen) {
    return fc27_lz4_decompress_at(src, slen, dst, dlen, NULL);
}

// at (opcional): onde parou (entrada e saída) e por quê, para o diagnóstico
long fc27_lz4_decompress_at(const uint8_t *src, size_t slen, uint8_t *dst, size_t dlen, Fc27Lz4Stop *at) {
    size_t ip = 0, op = 0;
#define FAIL(r) do { if (at) { at->ip = ip; at->op = op; at->why = (r); } return -1; } while (0)
    while (ip < slen) {
        uint8_t token = src[ip++];
        size_t lit = token >> 4;
        if (lit == 15) {
            uint8_t b;
            do { if (ip >= slen) FAIL("comprimento além do fim da entrada"); b = src[ip++]; lit += b; } while (b == 255);
        }
        if (lit > slen - ip) FAIL("literais além do fim da entrada");
        if (lit > dlen - op) FAIL("literais além do tamanho do segmento");
        for (size_t i = 0; i < lit; i++) dst[op + i] = src[ip + i];
        ip += lit; op += lit;
        if (ip >= slen) break;                 // o último bloco só tem literais
        if (slen - ip < 2) FAIL("offset de match truncado");
        size_t off = src[ip] | (size_t)src[ip + 1] << 8;
        ip += 2;
        if (!off) FAIL("offset de match zero");
        if (off > op) FAIL("offset de match antes do início");
        size_t len = (token & 15) + 4;
        if ((token & 15) == 15) {
            uint8_t b;
            do { if (ip >= slen) FAIL("comprimento além do fim da entrada"); b = src[ip++]; len += b; } while (b == 255);
        }
        if (len > dlen - op) FAIL("match além do tamanho do segmento");
        for (size_t i = 0; i < len; i++, op++) dst[op] = dst[op - off];   // sobreposição permitida, byte a byte
    }
    if (at) { at->ip = ip; at->op = op; at->why = op == dlen ? "" : "a entrada acabou antes do fim do segmento"; }
    return (long)op;
#undef FAIL
}
