// Descompressor de blocos LZ4 (formato de bloco público, sem frame), o que os segmentos de NSO usam. Escrito para este projeto.
#include "fc27.h"

long fc27_lz4_decompress(const uint8_t *src, size_t slen, uint8_t *dst, size_t dlen) {
    size_t ip = 0, op = 0;
    while (ip < slen) {
        uint8_t token = src[ip++];
        size_t lit = token >> 4;
        if (lit == 15) {
            uint8_t b;
            do { if (ip >= slen) return -1; b = src[ip++]; lit += b; } while (b == 255);
        }
        if (lit > slen - ip || lit > dlen - op) return -1;
        for (size_t i = 0; i < lit; i++) dst[op + i] = src[ip + i];
        ip += lit; op += lit;
        if (ip >= slen) break;                 // o último bloco só tem literais
        if (slen - ip < 2) return -1;
        size_t off = src[ip] | (size_t)src[ip + 1] << 8;
        ip += 2;
        if (!off || off > op) return -1;
        size_t len = (token & 15) + 4;
        if ((token & 15) == 15) {
            uint8_t b;
            do { if (ip >= slen) return -1; b = src[ip++]; len += b; } while (b == 255);
        }
        if (len > dlen - op) return -1;
        for (size_t i = 0; i < len; i++, op++) dst[op] = dst[op - off];   // sobreposição permitida, byte a byte
    }
    return (long)op;
}
