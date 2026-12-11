// Programa de teste do runtime do FC 27 Amaral: um módulo ARM64 no formato do Switch, sem libc, que usa o kernel do Horizon como o
// SDK do jogo usa (svcs, TLS por TPIDRRO_EL0, TPIDR_EL0 de usuário, árbitro de mutex/condvar, endereços, eventos, threads, IPC com o sm:
// em TIPC e em CMIF com domínio). Passa pelo mesmo caminho do jogo: NSO → recompilação (.fx) → carregador → execução nativa.
// Variantes (compiladas com -DVARIANT=n):
//   0: tudo e ExitProcess com "FC27-GUEST ok"
//   1: pede o serviço fsp-srv ao sm: (ainda não existe) → o runtime registra "serviço fsp-srv" como o primeiro ausente
//   2: um svc que o runtime não tem (0x7F)
//   3: lê um endereço nulo → falha registrada com módulo+offset
#include <stddef.h>
#include <stdint.h>

#ifndef VARIANT
#define VARIANT 0
#endif

// ---- svcs -----------------------------------------------------------------------------------------------------------------------
typedef struct { uint64_t x[8]; } R;
#define SVC(n, r) do {                                                                                                         \
    register uint64_t a0 __asm__("x0") = (r)->x[0], a1 __asm__("x1") = (r)->x[1], a2 __asm__("x2") = (r)->x[2],              \
        a3 __asm__("x3") = (r)->x[3], a4 __asm__("x4") = (r)->x[4], a5 __asm__("x5") = (r)->x[5], a6 __asm__("x6") = (r)->x[6], \
        a7 __asm__("x7") = (r)->x[7];                                                                                         \
    __asm__ volatile("svc #" #n : "+r"(a0), "+r"(a1), "+r"(a2), "+r"(a3), "+r"(a4), "+r"(a5), "+r"(a6), "+r"(a7)          \
                     :: "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");                        \
    (r)->x[0] = a0; (r)->x[1] = a1; (r)->x[2] = a2; (r)->x[3] = a3;                                                           \
    (r)->x[4] = a4; (r)->x[5] = a5; (r)->x[6] = a6; (r)->x[7] = a7;                                                           \
} while (0)

static uint64_t slen(const char *s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char *s) { R r = { { (uint64_t)s, slen(s) } }; SVC(0x27, &r); }
static void hex(char *o, uint64_t v) { for (int i = 15; i >= 0; i--) { o[i] = "0123456789abcdef"[v & 15]; v >>= 4; } o[16] = 0; }
static void say_hex(const char *p, uint64_t v) {
    char line[128]; int k = 0;
    while (*p && k < 100) line[k++] = *p++;
    hex(line + k, v); say(line);
}
static void fail(const char *what, uint64_t v) { say_hex(what, v); R r = { { 0 } }; SVC(0x26, &r); for (;;) {} }
#define CHECK(c, what, v) do { if (!(c)) fail("FALHA " what " ", (uint64_t)(v)); } while (0)

static uint64_t tick(void) { R r = { { 0 } }; SVC(0x1E, &r); return r.x[0]; }
static void sleep_ns(int64_t ns) { R r = { { (uint64_t)ns } }; SVC(0x0B, &r); }
static uint8_t *tls(void) { uint64_t v; __asm__ volatile("mrs %0, tpidrro_el0" : "=r"(v)); return (uint8_t *)v; }
static uint32_t my_handle(void) { return *(volatile uint32_t *)(tls() + 0x1F8); }
static uint64_t get_info(uint32_t id0, uint32_t h, uint64_t id1) { R r = { { 0, id0, h, id1 } }; SVC(0x29, &r); CHECK(!r.x[0], "GetInfo", id0); return r.x[1]; }
static void close_handle(uint32_t h) { R r = { { h } }; SVC(0x16, &r); }

// ---- relocação própria (sem rtld) ---------------------------------------------------------------------------------------------
typedef struct { int64_t tag; uint64_t val; } Dyn;
typedef struct { uint64_t off, info; int64_t addend; } Rela;
void fc_relocate(uint8_t *base, const Dyn *dyn) {
    const Rela *rela = 0; uint64_t relasz = 0;
    for (; dyn->tag; dyn++) { if (dyn->tag == 7) rela = (const Rela *)(base + dyn->val); else if (dyn->tag == 8) relasz = dyn->val; }
    for (uint64_t i = 0; rela && i < relasz / sizeof(Rela); i++)
        if ((uint32_t)rela[i].info == 1027) *(uint64_t *)(base + rela[i].off) = (uint64_t)base + (uint64_t)rela[i].addend;   // R_AARCH64_RELATIVE
}

// ---- mutex e condvar do jeito do nn::os -----------------------------------------------------------------------------------------
#define WAITERS 0x40000000u
static void mutex_lock(uint32_t *m) {
    uint32_t tag = my_handle();
    for (;;) {
        uint32_t cur = __atomic_load_n(m, __ATOMIC_ACQUIRE);
        if (cur == 0) { if (__atomic_compare_exchange_n(m, &cur, tag, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return; continue; }
        if (!(cur & WAITERS) && !__atomic_compare_exchange_n(m, &cur, cur | WAITERS, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) continue;
        R r = { { cur & ~WAITERS, (uint64_t)m, tag } }; SVC(0x1A, &r);
        CHECK(!r.x[0], "ArbitrateLock", r.x[0]);
        if ((__atomic_load_n(m, __ATOMIC_ACQUIRE) & ~WAITERS) == tag) return;
    }
}
static void mutex_unlock(uint32_t *m) {
    uint32_t tag = my_handle();
    if (__atomic_compare_exchange_n(m, &tag, 0, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) return;
    R r = { { (uint64_t)m } }; SVC(0x1B, &r);
    CHECK(!r.x[0], "ArbitrateUnlock", r.x[0]);
}
static void cv_wait(uint32_t *cv, uint32_t *m) { R r = { { (uint64_t)m, (uint64_t)cv, my_handle(), (uint64_t)-1 } }; SVC(0x1C, &r); CHECK(!r.x[0], "WaitProcessWideKey", r.x[0]); }
static void cv_signal(uint32_t *cv, int n) { R r = { { (uint64_t)cv, (uint64_t)(int64_t)n } }; SVC(0x1D, &r); }

// ---- threads ------------------------------------------------------------------------------------------------------------------
void fc_thread_entry(void);
typedef struct Job { uint32_t handle; int kind; int id; } Job;
static uint32_t g_mutex, g_cv, g_counter, g_queue, g_done_workers, g_addr_word;
static uint64_t g_tls_seen[8];
static uint32_t g_ev_w, g_ev_r;

void fc_thread_main(Job *j) {
    *(volatile uint32_t *)(tls() + 0x1F8) = j->handle;
    g_tls_seen[j->id] = (uint64_t)tls();
    if (j->kind == 0) {                       // contador sob o mutex
        for (int i = 0; i < 2000; i++) { mutex_lock(&g_mutex); uint32_t v = g_counter; if ((i & 63) == 0) sleep_ns(0); g_counter = v + 1; mutex_unlock(&g_mutex); }
    } else if (j->kind == 1) {                // consumidor com condvar
        mutex_lock(&g_mutex);
        while (!g_queue) cv_wait(&g_cv, &g_mutex);
        g_queue--; g_done_workers++;
        mutex_unlock(&g_mutex);
    } else if (j->kind == 2) {                // espera em endereço até o valor mudar
        R r = { { (uint64_t)&g_addr_word, 0 /* WaitIfLessThan */, 1, (uint64_t)-1 } }; SVC(0x34, &r);
        __atomic_fetch_add(&g_done_workers, 1, __ATOMIC_SEQ_CST);
    } else if (j->kind == 3) {                // sinaliza um evento
        sleep_ns(1000000);
        R r = { { g_ev_w } }; SVC(0x11, &r);
    }
}

static uint8_t *g_heap; static uint64_t g_heap_used;
static void *halloc(uint64_t n) { void *p = g_heap + g_heap_used; g_heap_used += (n + 0xFFF) & ~0xFFFull; return p; }

static uint32_t spawn(Job *j) {
    uint8_t *stack = halloc(0x10000);
    R r = { { 0, (uint64_t)fc_thread_entry, (uint64_t)j, (uint64_t)(stack + 0x10000), 44, (uint64_t)-2 } }; SVC(0x08, &r);
    CHECK(!r.x[0], "CreateThread", r.x[0]);
    j->handle = (uint32_t)r.x[1];
    R s = { { j->handle } }; SVC(0x09, &s);
    CHECK(!s.x[0], "StartThread", s.x[0]);
    return j->handle;
}
static void join(uint32_t h) { R r = { { 0, (uint64_t)&h, 1, (uint64_t)-1 } }; SVC(0x18, &r); CHECK(!r.x[0], "WaitSynchronization(thread)", r.x[0]); close_handle(h); }

// ---- IPC ----------------------------------------------------------------------------------------------------------------------
static uint32_t W(int i) { return ((volatile uint32_t *)tls())[i]; }
static void SETW(int i, uint32_t v) { ((volatile uint32_t *)tls())[i] = v; }
static uint64_t ipc(uint32_t h) { R r = { { h } }; SVC(0x21, &r); return r.x[0]; }

// resposta: handles movidos e começo dos dados
static int resp_parse(uint32_t *moved, int *nmoved) {
    int i = 2; *nmoved = 0;
    if (W(1) >> 31) { uint32_t sp = W(i++); if (sp & 1) i += 2; i += (int)((sp >> 1) & 15); int nm = (int)((sp >> 5) & 15); for (int k = 0; k < nm; k++) moved[(*nmoved)++] = W(i++); }
    return i;
}

static uint32_t tipc_get_service(uint32_t sm, const char *name) {
    uint64_t n = 0; for (int i = 0; name[i] && i < 8; i++) n |= (uint64_t)(uint8_t)name[i] << (8 * i);
    SETW(0, 16 + 1); SETW(1, 2); SETW(2, (uint32_t)n); SETW(3, (uint32_t)(n >> 32));
    CHECK(!ipc(sm), "SendSyncRequest(tipc)", 0);
    uint32_t mv[8]; int nm; int i = resp_parse(mv, &nm);
    CHECK(W(i) == 0, "GetServiceHandle resultado", W(i));
    CHECK(nm == 1, "GetServiceHandle sem handle", nm);
    return mv[0];
}

// CMIF: cabeçalho, (domínio), SFCI, dados. Devolve o índice da palavra dos dados de saída.
static int cmif(uint32_t h, int type, int domain_obj, uint32_t cmd, const void *data, uint32_t dsize, uint32_t *result, uint32_t *moved, int *nmoved) {
    for (int i = 0; i < 64; i++) SETW(i, 0);
    uint32_t extra = domain_obj ? 16 : 0;
    uint32_t words = (16 + extra + 16 + dsize + 3) / 4;
    SETW(0, (uint32_t)type); SETW(1, words);
    uint8_t *raw = tls() + 8, *p = (uint8_t *)(((uint64_t)raw + 15) & ~15ull);
    if (domain_obj) { uint32_t dh[4] = { 1 | ((16 + dsize) << 16), (uint32_t)domain_obj, 0, 0 }; for (int k = 0; k < 4; k++) ((uint32_t *)p)[k] = dh[k]; p += 16; }
    ((uint32_t *)p)[0] = 0x49434653; ((uint32_t *)p)[1] = 0; ((uint32_t *)p)[2] = cmd; ((uint32_t *)p)[3] = 0;
    for (uint32_t k = 0; k < dsize; k++) p[16 + k] = ((const uint8_t *)data)[k];
    CHECK(!ipc(h), "SendSyncRequest(cmif)", cmd);
    uint32_t mv[8]; int nm; int i = resp_parse(mv, &nm);
    if (moved) { for (int k = 0; k < nm; k++) moved[k] = mv[k]; *nmoved = nm; }
    uint8_t *q = (uint8_t *)(((uint64_t)(tls() + 4 * i) + 15) & ~15ull);
    if (domain_obj) q += 16;
    CHECK(((uint32_t *)q)[0] == 0x4F434653, "resposta sem SFCO", ((uint32_t *)q)[0]);
    *result = ((uint32_t *)q)[2];
    return (int)((q + 16 - tls()) / 4);
}

static uint32_t connect_sm(void) {
    static const char name[12] = "sm:";
    R r = { { 0, (uint64_t)name } }; SVC(0x1F, &r);
    CHECK(!r.x[0], "ConnectToNamedPort(sm:)", r.x[0]);
    return (uint32_t)r.x[1];
}

// ---- programa ---------------------------------------------------------------------------------------------------------------------
static const char *const k_words[] = { "passe", "chute", "troca", "pausa" };   // relocações
static int counter = 7;
uint32_t fc_zeros[256] __attribute__((used));

uint64_t fc_main(uint32_t main_handle) {
    say("FC27-GUEST inicio");
    *(volatile uint32_t *)(tls() + 0x1F8) = main_handle;
    // relocações, data, bss
    uint64_t sum = 0;
    for (int i = 0; i < 4; i++) for (const char *w = k_words[i]; *w; w++) sum = sum * 31 + (uint8_t)*w;
    CHECK(sum == 0x872d4cfe6e9a6270ull, "relocacoes", sum);
    for (int i = 0; i < 256; i++) CHECK(!((volatile uint32_t *)fc_zeros)[i], "bss", i);
    counter += 35; CHECK(counter == 42, ".data", counter);
    // TLS de usuário (TPIDR_EL0 do guest)
    uint64_t u = 0x1234567890ull, v;
    __asm__ volatile("msr tpidr_el0, %0" :: "r"(u));
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(v));
    CHECK(v == u, "tpidr_el0", v);
    // memória
    R r = { { 0, 0x400000 } }; SVC(0x01, &r);
    CHECK(!r.x[0] && r.x[1], "SetHeapSize", r.x[0]);
    g_heap = (uint8_t *)r.x[1];
    for (int i = 0; i < 0x400000; i += 4096) g_heap[i] = (uint8_t)i;
    uint8_t mi[40]; uint64_t me = (uint64_t)&fc_main;
    R q = { { (uint64_t)mi, 0, me } }; SVC(0x06, &q);
    CHECK(!q.x[0] && mi[16] == 3 && mi[24] == 5, "QueryMemory do texto", mi[16] | mi[24] << 8);
    say_hex("FC27-GUEST heap ", (uint64_t)g_heap);
    // relógio
    uint64_t a = tick(); sleep_ns(2000000); uint64_t b = tick();
    CHECK(b > a, "relogio", b - a);
    uint64_t c1; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(c1));
    CHECK(c1 >= b, "cntpct", c1);
    // MapMemory: um apelido do heap no stack region (o nn::os faz isso com as pilhas)
    uint64_t sreg = get_info(14, 0, 0);
    uint8_t *src = halloc(0x10000);
    src[123] = 0x5A;
    R mm = { { sreg + 0x100000, (uint64_t)src, 0x10000 } }; SVC(0x04, &mm);
    CHECK(!mm.x[0], "MapMemory", mm.x[0]);
    CHECK(((volatile uint8_t *)(sreg + 0x100000))[123] == 0x5A, "MapMemory apelido", 0);
    R um = { { sreg + 0x100000, (uint64_t)src, 0x10000 } }; SVC(0x05, &um);
    CHECK(!um.x[0], "UnmapMemory", um.x[0]);

    // threads e mutex
    Job jobs[8];
    uint32_t hs[4];
    for (int i = 0; i < 4; i++) { jobs[i] = (Job){ 0, 0, i }; hs[i] = spawn(&jobs[i]); }
    for (int i = 0; i < 4; i++) join(hs[i]);
    CHECK(g_counter == 8000, "contador sob mutex", g_counter);
    for (int i = 0; i < 4; i++) for (int k = i + 1; k < 4; k++) CHECK(g_tls_seen[i] != g_tls_seen[k], "TLS por thread", i);
    say("FC27-GUEST threads e mutex ok");
    // condvar: 3 consumidores
    g_done_workers = 0;
    for (int i = 0; i < 3; i++) { jobs[i] = (Job){ 0, 1, i }; hs[i] = spawn(&jobs[i]); }
    sleep_ns(3000000);
    for (int i = 0; i < 3; i++) { mutex_lock(&g_mutex); g_queue++; cv_signal(&g_cv, 1); mutex_unlock(&g_mutex); }
    for (int i = 0; i < 3; i++) join(hs[i]);
    CHECK(g_done_workers == 3 && g_queue == 0, "condvar", g_done_workers);
    say("FC27-GUEST condvar ok");
    // WaitForAddress / SignalToAddress
    g_done_workers = 0; g_addr_word = 0;
    for (int i = 0; i < 2; i++) { jobs[i] = (Job){ 0, 2, i }; hs[i] = spawn(&jobs[i]); }
    sleep_ns(3000000);
    R sa = { { (uint64_t)&g_addr_word, 1 /* SignalAndIncrementIfEqual */, 0, (uint64_t)-1 } }; SVC(0x35, &sa);
    CHECK(!sa.x[0], "SignalToAddress", sa.x[0]);
    for (int i = 0; i < 2; i++) join(hs[i]);
    CHECK(g_done_workers == 2 && g_addr_word == 1, "WaitForAddress", g_addr_word);
    say("FC27-GUEST enderecos ok");
    // eventos
    R ce = { { 0 } }; SVC(0x45, &ce);
    CHECK(!ce.x[0], "CreateEvent", ce.x[0]);
    g_ev_w = (uint32_t)ce.x[1]; g_ev_r = (uint32_t)ce.x[2];
    jobs[0] = (Job){ 0, 3, 0 }; hs[0] = spawn(&jobs[0]);
    R ws = { { 0, (uint64_t)&g_ev_r, 1, 2000000000ull } }; SVC(0x18, &ws);
    CHECK(!ws.x[0] && ws.x[1] == 0, "evento", ws.x[0]);
    join(hs[0]);
    R tmo = { { 0, (uint64_t)&g_ev_r, 1, 1000000 } }; R clr = { { g_ev_r } }; SVC(0x17, &clr); SVC(0x18, &tmo);
    CHECK(tmo.x[0] == (1u | 117u << 9), "evento com prazo", tmo.x[0]);
    say("FC27-GUEST eventos ok");

    // IPC: sm: em TIPC
    uint32_t sm = connect_sm();
    SETW(0, 16 + 0); SETW(1, 0x80000000u); SETW(2, 1); SETW(3, 0); SETW(4, 0);    // RegisterClient com pid
    CHECK(!ipc(sm), "RegisterClient(tipc)", 0);
    { uint32_t mv[8]; int nm; int i = resp_parse(mv, &nm); CHECK(W(i) == 0, "RegisterClient resultado", W(i)); }
    say("FC27-GUEST sm: tipc ok");
    // CMIF numa segunda sessão, convertida em domínio
    uint32_t sm2 = connect_sm();
    uint32_t res, mv[8]; int nm;
    uint64_t pid = 0;
    int o = cmif(sm2, 5, 0, 3, 0, 0, &res, mv, &nm);                                 // QueryPointerBufferSize
    CHECK(res == 0 && (W(o) & 0xFFFF) == 0x8000, "QueryPointerBufferSize", W(o));
    o = cmif(sm2, 5, 0, 0, 0, 0, &res, mv, &nm);                                     // ConvertCurrentObjectToDomain
    uint32_t obj = W(o);
    CHECK(res == 0 && obj == 1, "ConvertToDomain", obj);
    cmif(sm2, 4, (int)obj, 0, &pid, 8, &res, mv, &nm);                               // RegisterClient pelo domínio
    CHECK(res == 0, "RegisterClient(domínio)", res);
    say("FC27-GUEST sm: cmif e dominio ok");
    close_handle(sm2);

#if VARIANT == 1
    say("FC27-GUEST pedindo fsp-srv");
    tipc_get_service(sm, "fsp-srv");
#elif VARIANT == 2
    say("FC27-GUEST chamando um svc inexistente");
    { R x = { { 0 } }; SVC(0x7F, &x); }
#elif VARIANT == 3
    say("FC27-GUEST lendo o endereco nulo");
    { volatile uint64_t *np = (volatile uint64_t *)(uint64_t)(counter - 42); say_hex("valor ", *np); }
#endif
    (void)tipc_get_service;
    close_handle(sm);
    say("FC27-GUEST ok");
    return 0;
}
