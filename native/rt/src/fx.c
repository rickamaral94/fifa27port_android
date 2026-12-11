// Carregador de .fx: põe a imagem recompilada no code region do guest, preenche os literais das ilhas com o ponto de entrada do kernel
// HLE, aplica as proteções e descreve as regiões como o Horizon descreveria um módulo carregado (o rtld do jogo percorre o espaço com
// QueryMemory e procura módulos nas regiões de código; as ilhas aparecem como Inaccessible para ele não as confundir com módulos).
#include "rt.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

void fc27_svc_common(void);

static int rd_all(int fd, void *dst, uint64_t n, uint64_t off) {
    uint8_t *p = dst;
    while (n) {
        ssize_t r = pread(fd, p, n > (1u << 30) ? (1u << 30) : (size_t)n, (off_t)off);
        if (r <= 0) return -1;
        p += r; n -= (uint64_t)r; off += (uint64_t)r;
    }
    return 0;
}

#define ALIGN_UP(x, a) (((x) + (a) - 1) & ~(uint64_t)((a) - 1))

int fx_load(const char *path, FxModule *m, char *err, size_t cap) {
    memset(m, 0, sizeof *m);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { snprintf(err, cap, "%s: %s", path, strerror(errno)); return -1; }
    FxHeader h;
    struct stat st;
    if (fstat(fd, &st) || rd_all(fd, &h, sizeof h, 0) || memcmp(h.magic, FX_MAGIC, 8)) { snprintf(err, cap, "%s: não é um .fx", path); close(fd); return -1; }
    if (h.version != FX_VERSION || h.header_size != sizeof h) { snprintf(err, cap, "%s: .fx versão %u (esperada %u): prepare o jogo de novo", path, h.version, FX_VERSION); close(fd); return -1; }
    if (h.pre_size % FX_PAGE || h.module_size % FX_PAGE || h.post_size % FX_PAGE || h.image_size != h.pre_size + h.module_size + h.post_size ||
        h.file_module_len > h.module_size || h.trap_off + (uint64_t)h.trap_count * sizeof(FxTrap) > (uint64_t)st.st_size ||
        h.text_size == 0 || h.text_off + h.text_size > h.module_size || h.ro_off + h.ro_size > h.module_size || h.data_off + h.data_size > h.module_size) {
        snprintf(err, cap, "%s: cabeçalho .fx inconsistente", path); close(fd); return -1;
    }
    uint64_t base = mem_alloc_region(h.image_size, MS_CODE, 5);
    if (!base) { snprintf(err, cap, "%s: sem espaço no code region para %llu MB", path, (unsigned long long)(h.image_size >> 20)); close(fd); return -1; }
    uint8_t *img = (uint8_t *)(uintptr_t)base;
    uint64_t mod = base + h.pre_size, post = mod + h.module_size;
    if (rd_all(fd, img, h.pre_size, h.file_pre_off) || rd_all(fd, img + h.pre_size, h.file_module_len, h.file_module_off) ||
        rd_all(fd, img + h.pre_size + h.module_size, h.post_size, h.file_post_off)) {
        snprintf(err, cap, "%s: leitura incompleta", path); close(fd); return -1;
    }
    if (h.trap_count) {
        m->traps = malloc((size_t)h.trap_count * sizeof(FxTrap));
        if (!m->traps || rd_all(fd, m->traps, (uint64_t)h.trap_count * sizeof(FxTrap), h.trap_off)) { snprintf(err, cap, "%s: tabela de traps", path); close(fd); return -1; }
        m->ntraps = h.trap_count;
    }
    close(fd);
    // literais das ilhas: o endereço do kernel HLE
    uint64_t entry = (uint64_t)(uintptr_t)&fc27_svc_common;
    if (h.pre_size) memcpy(img + FX_ISLAND_LIT, &entry, 8);
    if (h.post_size) memcpy(img + h.pre_size + h.module_size + FX_ISLAND_LIT, &entry, 8);
    __builtin___clear_cache((char *)img, (char *)img + h.image_size);

    // proteções do host (páginas de 16 KB: os segmentos do Switch são alinhados a 4 KB, então arredonda para o mais permissivo)
    uint64_t text_end = ALIGN_UP(mod + h.text_off + h.text_size, 0x1000);
    uint64_t ro_end = ALIGN_UP(mod + h.ro_off + h.ro_size, 0x1000);
    long pg = sysconf(_SC_PAGESIZE);
    uint64_t hp = pg > 0 ? (uint64_t)pg : 4096;
    if (h.pre_size && mprotect(img, h.pre_size, PROT_READ | PROT_EXEC)) goto prot_fail;
    {
        uint64_t xe = ALIGN_UP(text_end, hp), ws = ro_end & ~(hp - 1);
        if (ws >= xe) {
            if (mprotect((void *)(uintptr_t)mod, xe - mod, PROT_READ | PROT_EXEC)) goto prot_fail;
            if (ws > xe && mprotect((void *)(uintptr_t)xe, ws - xe, PROT_READ)) goto prot_fail;
            if (post > ws && mprotect((void *)(uintptr_t)ws, post - ws, PROT_READ | PROT_WRITE)) goto prot_fail;
        } else {   // módulo pequeno: a mesma página do host tem texto e data
            if (ws > mod && mprotect((void *)(uintptr_t)mod, ws - mod, PROT_READ | PROT_EXEC)) goto prot_fail;
            if (mprotect((void *)(uintptr_t)ws, xe - ws, PROT_READ | PROT_WRITE | PROT_EXEC)) goto prot_fail;
            if (post > xe && mprotect((void *)(uintptr_t)xe, post - xe, PROT_READ | PROT_WRITE)) goto prot_fail;
        }
        if (h.post_size && mprotect((void *)(uintptr_t)post, h.post_size, PROT_READ | PROT_EXEC)) goto prot_fail;
    }
    // como o guest vê
    if (h.pre_size) mem_set(base, h.pre_size, MS_INACCESSIBLE, 0, 0);
    mem_set(mod, text_end - mod, MS_CODE, 5, 0);
    if (ro_end > text_end) mem_set(text_end, ro_end - text_end, MS_CODE, 1, 0);
    if (post > ro_end) mem_set(ro_end, post - ro_end, MS_CODEDATA, 3, 0);
    if (h.post_size) mem_set(post, h.post_size, MS_INACCESSIBLE, 0, 0);

    snprintf(m->name, sizeof m->name, "%.31s", h.name);
    m->base = base; m->image_size = h.image_size; m->mod_base = mod; m->text_size = h.text_size; m->mod_size = h.module_size;
    memcpy(m->build_id, h.build_id, 32);
    return 0;
prot_fail:
    snprintf(err, cap, "%s: mprotect: %s", path, strerror(errno));
    return -1;
}

const FxTrap *fx_find_trap(const FxModule *m, uint32_t off) {
    uint32_t lo = 0, hi = m->ntraps;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (m->traps[mid].text_off < off) lo = mid + 1; else hi = mid;
    }
    return lo < m->ntraps && m->traps[lo].text_off == off ? &m->traps[lo] : NULL;
}
