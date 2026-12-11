// Espaço de endereços do guest. O código do jogo usa ponteiros absolutos e roda nativo, então endereço do guest = endereço do host: o
// runtime reserva um bloco grande (PROT_NONE, sem commit) e divide como o Horizon divide o de um processo:
//   code (módulos, TLS)  |  heap (svcSetHeapSize)  |  alias (MapPhysicalMemory, MapMemory)  |  stack (MapMemory das pilhas)
// O heap é um memfd: o MapMemory do Horizon (que o nn::os usa para as pilhas das threads) cria um apelido das mesmas páginas em outro
// endereço, e no Linux isso é um segundo mmap do mesmo arquivo.
#include "rt.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 1
#endif

typedef struct Region { uint64_t base, size; uint32_t state, perm, attr; } Region;
static Region *g_reg; static int g_nreg, g_capreg;
static pthread_mutex_t g_ml = PTHREAD_MUTEX_INITIALIZER;   // a lista de regiões

static int host_prot(uint32_t perm) { return (perm & 1 ? PROT_READ : 0) | (perm & 2 ? PROT_WRITE : 0) | (perm & 4 ? PROT_EXEC : 0); }

// Marca [addr, addr+size) com o estado dado, partindo e juntando regiões (com g_ml travado).
static void mem_set_locked(uint64_t addr, uint64_t size, uint32_t state, uint32_t perm, uint32_t attr) {
    if (!size) return;
    uint64_t end = addr + size;
    Region *out = malloc((size_t)(g_nreg + 3) * sizeof *out);
    int n = 0, placed = 0;
    for (int i = 0; i < g_nreg; i++) {
        Region r = g_reg[i];
        uint64_t rend = r.base + r.size;
        if (rend <= addr || r.base >= end) {
            if (!placed && r.base >= end) { out[n++] = (Region){ addr, size, state, perm, attr }; placed = 1; }
            out[n++] = r; continue;
        }
        if (r.base < addr) out[n++] = (Region){ r.base, addr - r.base, r.state, r.perm, r.attr };
        if (!placed) { out[n++] = (Region){ addr, size, state, perm, attr }; placed = 1; }
        if (rend > end) out[n++] = (Region){ end, rend - end, r.state, r.perm, r.attr };
    }
    if (!placed) out[n++] = (Region){ addr, size, state, perm, attr };
    // junta vizinhas iguais
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (m && out[m - 1].base + out[m - 1].size == out[i].base && out[m - 1].state == out[i].state && out[m - 1].perm == out[i].perm && out[m - 1].attr == out[i].attr)
            out[m - 1].size += out[i].size;
        else out[m++] = out[i];
    }
    free(g_reg); g_reg = out; g_nreg = m; g_capreg = n + 3;
}

void mem_set(uint64_t addr, uint64_t size, uint32_t state, uint32_t perm, uint32_t attr) {
    pthread_mutex_lock(&g_ml); mem_set_locked(addr, size, state, perm, attr); pthread_mutex_unlock(&g_ml);
}

static const Region *find(uint64_t addr) {
    for (int i = 0; i < g_nreg; i++) if (addr >= g_reg[i].base && addr - g_reg[i].base < g_reg[i].size) return &g_reg[i];
    return NULL;
}

int guest_ptr_ok(uint64_t addr, uint64_t size) {
    if (!size) return 1;
    if (addr + size < addr) return 0;
    uint64_t a = addr;
    int ok = 1;
    pthread_mutex_lock(&g_ml);
    while (a < addr + size) {
        const Region *r = find(a);
        if (!r || r->state == MS_FREE || r->state == MS_INACCESSIBLE || !(r->perm & 1)) { ok = 0; break; }
        a = r->base + r->size;
        if (!a) break;
    }
    pthread_mutex_unlock(&g_ml);
    return ok;
}

int mem_init(uint64_t reserve) {
    if (!reserve) reserve = 32ull << 30;
    void *p = mmap(NULL, reserve, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) return -1;
    uint64_t base = ((uint64_t)p + 0x1FFFFF) & ~0x1FFFFFull;   // regiões alinhadas a 2 MB
    reserve -= base - (uint64_t)p;
    g_rt.as_base = base; g_rt.as_size = reserve & ~0x1FFFFFull;
    uint64_t q = g_rt.as_size / 16;
    g_rt.code_base = base;                g_rt.code_size = 3 * q;          // 6 GiB com a reserva padrão
    g_rt.heap_base = base + 3 * q;        g_rt.heap_size = 7 * q;          // 14 GiB
    g_rt.alias_base = base + 10 * q;      g_rt.alias_size = 4 * q;         // 8 GiB
    g_rt.stack_base = base + 14 * q;      g_rt.stack_size = 2 * q;         // 4 GiB
    g_rt.code_next = g_rt.code_base + 0x200000;
    g_rt.heap_cur = 0;
    g_rt.heap_fd = (int)syscall(SYS_memfd_create, "fc27-heap", MFD_CLOEXEC);
    if (g_rt.heap_fd < 0 || ftruncate(g_rt.heap_fd, (off_t)g_rt.heap_size)) return -1;
    // fora do bloco: inacessível; dentro: livre
    mem_set(0, base, MS_INACCESSIBLE, 0, 0);
    mem_set(base, g_rt.as_size, MS_FREE, 0, 0);
    mem_set(base + g_rt.as_size, 0xFFFFFFFFFFFFF000ull - (base + g_rt.as_size), MS_INACCESSIBLE, 0, 0);
    return 0;
}

uint64_t mem_alloc_region(uint64_t size, uint32_t state, uint32_t perm) {
    size = (size + FX_PAGE - 1) & ~(uint64_t)(FX_PAGE - 1);
    uint64_t a = g_rt.code_next;
    if (a + size > g_rt.code_base + g_rt.code_size) return 0;
    if (mmap((void *)a, size, host_prot(perm) | PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return 0;
    g_rt.code_next = a + size + 0x100000;       // um vão entre módulos, como o ASLR do Horizon deixa
    mem_set(a, size, state, perm, 0);
    return a;
}

// svc::MemoryInfo: u64 addr, u64 size, u32 state, u32 attr, u32 perm, u32 ipc_refcount, u32 device_refcount, u32 padding
uint32_t svc_query_memory(uint64_t info_ptr, uint64_t addr) {
    pthread_mutex_lock(&g_ml);
    const Region *r = find(addr);
    Region v = r ? *r : (Region){ addr, 0x1000, MS_INACCESSIBLE, 0, 0 };
    pthread_mutex_unlock(&g_ml);
    if (!guest_ptr_ok(info_ptr, 40)) return R_INVALID_POINTER;
    uint8_t *o = (uint8_t *)info_ptr;
    uint32_t pad = 0;
    memcpy(o, &v.base, 8); memcpy(o + 8, &v.size, 8);
    memcpy(o + 16, &v.state, 4); memcpy(o + 20, &v.attr, 4); memcpy(o + 24, &v.perm, 4);
    memcpy(o + 28, &pad, 4); memcpy(o + 32, &pad, 4); memcpy(o + 36, &pad, 4);
    return RC_OK;
}

uint32_t svc_set_heap_size(uint64_t size, uint64_t *out) {
    if (size & 0x1FFFFF) return R_INVALID_SIZE;
    if (size > g_rt.heap_size) return R_OUT_OF_MEMORY;
    pthread_mutex_lock(&g_ml);
    uint64_t cur = g_rt.heap_cur;
    if (size > cur) {
        if (mmap((void *)(g_rt.heap_base + cur), size - cur, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, g_rt.heap_fd, (off_t)cur) == MAP_FAILED) {
            pthread_mutex_unlock(&g_ml);
            rt_log("SetHeapSize(0x%llx): mmap falhou: %s", (unsigned long long)size, strerror(errno));
            return R_OUT_OF_MEMORY;
        }
        mem_set_locked(g_rt.heap_base + cur, size - cur, MS_NORMAL, 3, 0);
    } else if (size < cur) {
        mmap((void *)(g_rt.heap_base + size), cur - size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
        fallocate(g_rt.heap_fd, 0x03 /* PUNCH_HOLE|KEEP_SIZE */, (off_t)size, (off_t)(cur - size));
        mem_set_locked(g_rt.heap_base + size, cur - size, MS_FREE, 0, 0);
    }
    g_rt.heap_cur = size;
    pthread_mutex_unlock(&g_ml);
    *out = g_rt.heap_base;
    return RC_OK;
}

uint32_t svc_set_memory_permission(uint64_t addr, uint64_t size, uint32_t perm) {
    if ((addr | size) & 0xFFF) return R_INVALID_ADDRESS;
    if (perm & ~3u) return R_INVALID_PERM;
    pthread_mutex_lock(&g_ml);
    const Region *r = find(addr);
    if (!r || r->state == MS_FREE || addr + size > r->base + r->size) { pthread_mutex_unlock(&g_ml); return R_INVALID_MEMSTATE; }
    uint32_t st = r->state, at = r->attr;
    mprotect((void *)addr, size, host_prot(perm));
    mem_set_locked(addr, size, st, perm, at);
    pthread_mutex_unlock(&g_ml);
    return RC_OK;
}

uint32_t svc_set_memory_attribute(uint64_t addr, uint64_t size, uint32_t mask, uint32_t attr) {
    pthread_mutex_lock(&g_ml);
    const Region *r = find(addr);
    if (!r || r->state == MS_FREE) { pthread_mutex_unlock(&g_ml); return R_INVALID_MEMSTATE; }
    mem_set_locked(addr, size, r->state, r->perm, (r->attr & ~mask) | (attr & mask));
    pthread_mutex_unlock(&g_ml);
    return RC_OK;
}

static int in_range(uint64_t a, uint64_t n, uint64_t base, uint64_t size) { return a >= base && n <= size && a - base <= size - n; }

uint32_t svc_map_memory(uint64_t dst, uint64_t src, uint64_t size) {
    if ((dst | src | size) & 0xFFF || !size) return R_INVALID_ADDRESS;
    if (!in_range(src, size, g_rt.heap_base, g_rt.heap_cur)) { rt_log("MapMemory: origem 0x%llx fora do heap", (unsigned long long)src); return R_INVALID_MEMSTATE; }
    if (!in_range(dst, size, g_rt.stack_base, g_rt.stack_size) && !in_range(dst, size, g_rt.alias_base, g_rt.alias_size)) return R_INVALID_REGION;
    pthread_mutex_lock(&g_ml);
    if (mmap((void *)dst, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, g_rt.heap_fd, (off_t)(src - g_rt.heap_base)) == MAP_FAILED) {
        pthread_mutex_unlock(&g_ml); return R_OUT_OF_MEMORY;
    }
    mprotect((void *)src, size, PROT_NONE);
    mem_set_locked(src, size, MS_NORMAL, 0, 1 /* locked */);
    mem_set_locked(dst, size, MS_STACK, 3, 0);
    pthread_mutex_unlock(&g_ml);
    return RC_OK;
}

uint32_t svc_unmap_memory(uint64_t dst, uint64_t src, uint64_t size) {
    if ((dst | src | size) & 0xFFF || !size) return R_INVALID_ADDRESS;
    pthread_mutex_lock(&g_ml);
    mmap((void *)dst, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    mprotect((void *)src, size, PROT_READ | PROT_WRITE);
    mem_set_locked(dst, size, MS_FREE, 0, 0);
    mem_set_locked(src, size, MS_NORMAL, 3, 0);
    pthread_mutex_unlock(&g_ml);
    return RC_OK;
}

uint32_t svc_map_physical(uint64_t addr, uint64_t size) {
    if ((addr | size) & 0xFFF || !size) return R_INVALID_ADDRESS;
    if (!in_range(addr, size, g_rt.alias_base, g_rt.alias_size)) return R_INVALID_REGION;
    pthread_mutex_lock(&g_ml);
    if (mmap((void *)addr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) { pthread_mutex_unlock(&g_ml); return R_OUT_OF_MEMORY; }
    mem_set_locked(addr, size, MS_NORMAL, 3, 0);
    pthread_mutex_unlock(&g_ml);
    return RC_OK;
}

uint32_t svc_unmap_physical(uint64_t addr, uint64_t size) {
    if ((addr | size) & 0xFFF || !size) return R_INVALID_ADDRESS;
    pthread_mutex_lock(&g_ml);
    mmap((void *)addr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    mem_set_locked(addr, size, MS_FREE, 0, 0);
    pthread_mutex_unlock(&g_ml);
    return RC_OK;
}
