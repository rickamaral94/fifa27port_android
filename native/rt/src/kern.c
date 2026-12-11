// Kernel do Horizon em alto nível: tabela de handles, threads do guest (uma pthread cada), eventos, WaitSynchronization, o árbitro de
// mutex/condvar do nn::os (ArbitrateLock/Unlock, WaitProcessWideKeyAtomic/SignalProcessWideKey) e o de endereços (WaitForAddress/
// SignalToAddress). Tudo sob uma trava global (g_rt.k); cada thread dorme na própria variável de condição. A palavra do mutex do guest é
// lida e escrita com atômicos, porque o guest a mexe com ldaxr/stlxr ao mesmo tempo. Semântica conforme a documentação pública do
// Horizon (switchbrew: SVC, "Synchronization primitives").
#include "rt.h"

#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define HANDLE_MAX 4096
#define HANDLE_TAG 0x20000u
#define WAITERS    0x40000000u

static KHandle g_h[HANDLE_MAX];
static KThread *g_waiters[1024]; static int g_nwait;    // quem está dormindo em algum árbitro ou em WaitSynchronization

void fc27_enter_guest(KThread *t, uint64_t entry, uint64_t sp, uint64_t x0, uint64_t x1);

uint32_t k_handle_new(int type, void *obj) {
    for (int i = 1; i < HANDLE_MAX; i++) if (!g_h[i].type) { g_h[i].type = type; g_h[i].obj = obj; return HANDLE_TAG | (uint32_t)i; }
    return 0;
}
KHandle *k_handle_get(uint32_t h) {
    static _Thread_local KHandle self_thread;
    static KHandle self_proc = { KO_PROCESS, NULL };
    if (h == PSEUDO_THREAD) { self_thread.type = KO_THREAD; self_thread.obj = k_current(); return &self_thread; }
    if (h == PSEUDO_PROCESS) return &self_proc;
    if ((h & ~0xFFFFu) != HANDLE_TAG) return NULL;
    uint32_t i = h & 0xFFFF;
    if (!i || i >= HANDLE_MAX || !g_h[i].type) return NULL;
    return &g_h[i];
}
int k_handle_close(uint32_t h) {
    if (h == PSEUDO_THREAD || h == PSEUDO_PROCESS) return 0;
    KHandle *k = k_handle_get(h);
    if (!k) return -1;
    k->type = KO_NONE; k->obj = NULL;
    return 0;
}

KThread *k_current(void) {
    uint64_t *tp;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
    return (KThread *)(uintptr_t)tp[FX_TLS_SLOT_OFF / 8];
}
static void set_current(KThread *t) {
    uint64_t *tp;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
    tp[FX_TLS_SLOT_OFF / 8] = (uint64_t)(uintptr_t)t;
}

// ---- espera -----------------------------------------------------------------------------------------------------------------------
static void wait_add(KThread *t) { if (g_nwait < (int)(sizeof g_waiters / sizeof g_waiters[0])) g_waiters[g_nwait++] = t; }
static void wait_del(KThread *t) {
    for (int i = 0; i < g_nwait; i++) if (g_waiters[i] == t) { memmove(&g_waiters[i], &g_waiters[i + 1], (size_t)(g_nwait - i - 1) * sizeof *g_waiters); g_nwait--; return; }
}
static void wake(KThread *t, uint32_t result) { t->woken = 1; t->wake_result = result; pthread_cond_signal(&t->cv); }

// Dorme (com g_rt.k travado) até t->woken, cancelamento (se cancellable) ou o prazo. 0 acordado, 1 prazo, 2 cancelado.
static int k_sleep(KThread *t, int64_t timeout_ns, int cancellable) {
    struct timespec dl;
    if (timeout_ns > 0) {
        clock_gettime(CLOCK_MONOTONIC, &dl);
        uint64_t ns = (uint64_t)dl.tv_nsec + (uint64_t)timeout_ns;
        dl.tv_sec += (time_t)(ns / 1000000000ull); dl.tv_nsec = (long)(ns % 1000000000ull);
    }
    while (!t->woken) {
        if (cancellable && t->cancel) return 2;
        if (timeout_ns == 0) return 1;
        if (timeout_ns < 0) pthread_cond_wait(&t->cv, &g_rt.k);
        else if (pthread_cond_timedwait(&t->cv, &g_rt.k, &dl) == ETIMEDOUT && !t->woken) return 1;
    }
    return 0;
}

void k_wake_all_sync(void) {
    for (int i = 0; i < g_nwait; i++) if (g_waiters[i]->wait_kind == 1) { g_waiters[i]->woken = 1; pthread_cond_signal(&g_waiters[i]->cv); }
}

// ---- threads ----------------------------------------------------------------------------------------------------------------------
KThread *thread_create(uint64_t entry, uint64_t arg, uint64_t stack_top, int prio, int core, const char *name) {
    uint64_t a = mem_alloc_region(sizeof(KThread), MS_THREADLOCAL, 3);
    if (!a) return NULL;
    KThread *t = (KThread *)(uintptr_t)a;
    memset(t, 0, sizeof *t);
    pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&t->cv, &ca); pthread_condattr_destroy(&ca);
    t->entry = entry; t->arg = arg; t->stack_top = stack_top; t->prio = prio; t->core = core;
    pthread_mutex_lock(&g_rt.k);
    t->id = ++g_rt.next_thread_id;
    t->handle = k_handle_new(KO_THREAD, t);
    g_rt.nthreads++;
    if (g_rt.res) g_rt.res->threads_created++;
    pthread_mutex_unlock(&g_rt.k);
    snprintf(t->name, sizeof t->name, "%s", name ? name : "guest");
    return t;
}

static void *thread_runner(void *p) {
    KThread *t = p;
    uint64_t *tp;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
    if (tp[FX_TLS_SLOT_OFF / 8]) rt_log("aviso: o slot TLS_SLOT_APP do bionic já estava em uso (0x%llx) nesta thread", (unsigned long long)tp[FX_TLS_SLOT_OFF / 8]);
    set_current(t);
    trap_thread_init();
    if (!sigsetjmp(t->exit_jmp, 0)) {
        uint64_t x1 = t->handle == g_rt.main_handle ? t->handle : 0;
        fc27_enter_guest(t, t->entry, t->stack_top, t->arg, x1);
    }
    set_current(NULL);
    return NULL;
}

int thread_start(KThread *t) {
    pthread_attr_t at; pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 1u << 20);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    t->started = 1;
    int rc = pthread_create(&t->pt, &at, thread_runner, t);
    pthread_attr_destroy(&at);
    return rc;
}

void thread_exit_current(void) {
    KThread *t = k_current();
    pthread_mutex_lock(&g_rt.k);
    t->exited = 1;
    g_rt.nthreads--;
    k_wake_all_sync();
    pthread_mutex_unlock(&g_rt.k);
    siglongjmp(t->exit_jmp, 1);
}

// ---- eventos ----------------------------------------------------------------------------------------------------------------------
KEvent *event_new(const char *name, uint32_t *wh, uint32_t *rh) {
    KEvent *e = calloc(1, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name ? name : "");
    pthread_mutex_lock(&g_rt.k);
    if (wh) *wh = k_handle_new(KO_EVENT_W, e);
    if (rh) *rh = k_handle_new(KO_EVENT_R, e);
    pthread_mutex_unlock(&g_rt.k);
    return e;
}
void event_signal(KEvent *e) {
    pthread_mutex_lock(&g_rt.k);
    e->signaled = 1;
    k_wake_all_sync();
    pthread_mutex_unlock(&g_rt.k);
}

static int signaled(KHandle *h) {
    switch (h->type) {
    case KO_THREAD: return ((KThread *)h->obj)->exited;
    case KO_EVENT_R: case KO_EVENT_W: return ((KEvent *)h->obj)->signaled;
    default: return 0;
    }
}

uint32_t svc_wait_sync(int32_t *out_index, uint64_t handles_ptr, int32_t count, int64_t timeout) {
    if (count < 0 || count > 64) return R_OUT_OF_RANGE;
    if (count && !guest_ptr_ok(handles_ptr, (uint64_t)count * 4)) return R_INVALID_POINTER;
    uint32_t hs[64];
    if (count) memcpy(hs, (void *)(uintptr_t)handles_ptr, (size_t)count * 4);
    KThread *t = k_current();
    pthread_mutex_lock(&g_rt.k);
    uint32_t rc;
    for (;;) {
        if (t->cancel) { t->cancel = 0; rc = R_CANCELLED; break; }
        int hit = -1;
        for (int i = 0; i < count; i++) {
            KHandle *h = k_handle_get(hs[i]);
            if (!h) { rc = R_INVALID_HANDLE; goto out; }
            if (signaled(h)) { hit = i; break; }
        }
        if (hit >= 0) { *out_index = hit; rc = RC_OK; break; }
        if (timeout == 0) { rc = R_TIMED_OUT; break; }
        t->wait_kind = 1; t->woken = 0;
        wait_add(t);
        int r = k_sleep(t, timeout, 1);
        wait_del(t); t->wait_kind = 0;
        if (r == 2) { t->cancel = 0; rc = R_CANCELLED; break; }
        if (r == 1) {   // prazo: confere uma última vez
            for (int i = 0; i < count; i++) { KHandle *h = k_handle_get(hs[i]); if (h && signaled(h)) { *out_index = i; rc = RC_OK; goto out; } }
            rc = R_TIMED_OUT; break;
        }
    }
out:
    pthread_mutex_unlock(&g_rt.k);
    return rc;
}

uint32_t svc_cancel_sync(uint32_t h) {
    pthread_mutex_lock(&g_rt.k);
    KHandle *k = k_handle_get(h);
    if (!k || k->type != KO_THREAD) { pthread_mutex_unlock(&g_rt.k); return R_INVALID_HANDLE; }
    KThread *t = k->obj;
    t->cancel = 1;
    pthread_cond_signal(&t->cv);
    pthread_mutex_unlock(&g_rt.k);
    return RC_OK;
}

// ---- mutex e condvar do nn::os ----------------------------------------------------------------------------------------------------
static uint32_t ld32(uint64_t a) { return __atomic_load_n((uint32_t *)(uintptr_t)a, __ATOMIC_ACQUIRE); }
static void st32(uint64_t a, uint32_t v) { __atomic_store_n((uint32_t *)(uintptr_t)a, v, __ATOMIC_RELEASE); }
static int cas32(uint64_t a, uint32_t *expect, uint32_t v) { return __atomic_compare_exchange_n((uint32_t *)(uintptr_t)a, expect, v, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); }

// Entrega o mutex em addr ao próximo da fila (ou libera). Com g_rt.k travado.
static void release_mutex(uint64_t addr) {
    KThread *next = NULL; int more = 0;
    for (int i = 0; i < g_nwait; i++) {
        KThread *w = g_waiters[i];
        if (w->wait_kind != 2 || w->wait_addr != addr) continue;
        if (!next) next = w; else { more = 1; break; }
    }
    if (!next) { st32(addr, 0); return; }
    st32(addr, next->wait_tag | (more ? WAITERS : 0));
    next->wait_kind = 0;
    wake(next, RC_OK);
}

uint32_t svc_arbitrate_lock(uint32_t owner, uint64_t addr, uint32_t tag) {
    if (addr & 3) return R_INVALID_ADDRESS;
    if (!guest_ptr_ok(addr, 4)) return R_INVALID_POINTER;
    KThread *t = k_current();
    pthread_mutex_lock(&g_rt.k);
    // como o Horizon: primeiro a palavra (um valor antigo, de um dono que já saiu, só manda o guest tentar de novo), depois o handle
    uint32_t v = ld32(addr);
    if (v != (owner | WAITERS)) { pthread_mutex_unlock(&g_rt.k); return RC_OK; }
    KHandle *oh = k_handle_get(owner);
    if (!oh || oh->type != KO_THREAD) { pthread_mutex_unlock(&g_rt.k); return R_INVALID_HANDLE; }
    t->wait_kind = 2; t->wait_addr = addr; t->wait_tag = tag; t->woken = 0;
    wait_add(t);
    k_sleep(t, -1, 0);
    wait_del(t); t->wait_kind = 0;
    pthread_mutex_unlock(&g_rt.k);
    return t->wake_result;
}

uint32_t svc_arbitrate_unlock(uint64_t addr) {
    if (addr & 3) return R_INVALID_ADDRESS;
    if (!guest_ptr_ok(addr, 4)) return R_INVALID_POINTER;
    pthread_mutex_lock(&g_rt.k);
    release_mutex(addr);
    pthread_mutex_unlock(&g_rt.k);
    return RC_OK;
}

// Uma thread que saiu da condvar precisa do mutex de volta: pega se estiver livre, senão entra na fila do mutex
static int reacquire(KThread *w) {
    uint32_t cur = ld32(w->wait_addr);
    for (;;) {
        if (cur == 0) { if (cas32(w->wait_addr, &cur, w->wait_tag)) return 1; continue; }
        if (cur & WAITERS) break;
        if (cas32(w->wait_addr, &cur, cur | WAITERS)) break;
    }
    w->wait_kind = 2;   // agora espera o mutex
    return 0;
}

uint32_t svc_wait_cv(uint64_t mutex, uint64_t cv, uint32_t tag, int64_t timeout) {
    if ((mutex & 3) || !guest_ptr_ok(mutex, 4) || !guest_ptr_ok(cv, 4)) return R_INVALID_POINTER;
    KThread *t = k_current();
    pthread_mutex_lock(&g_rt.k);
    if (t->cancel) { t->cancel = 0; pthread_mutex_unlock(&g_rt.k); return R_CANCELLED; }
    release_mutex(mutex);
    st32(cv, 1);
    t->wait_kind = 3; t->wait_cv = cv; t->wait_addr = mutex; t->wait_tag = tag; t->woken = 0;
    wait_add(t);
    int r = k_sleep(t, timeout, 0);
    uint32_t rc = RC_OK;
    if (r == 1) {                 // prazo: sai da condvar e pega o mutex de volta
        rc = R_TIMED_OUT;
        if (t->wait_kind == 3) {
            if (!reacquire(t)) { t->woken = 0; k_sleep(t, -1, 0); }
        } else if (t->wait_kind == 2) { k_sleep(t, -1, 0); }
    } else rc = t->wake_result == RC_OK ? RC_OK : t->wake_result;
    wait_del(t); t->wait_kind = 0;
    pthread_mutex_unlock(&g_rt.k);
    return rc;
}

uint32_t svc_signal_cv(uint64_t cv, int32_t count) {
    pthread_mutex_lock(&g_rt.k);
    int n = 0;
    for (int i = 0; i < g_nwait && (count <= 0 || n < count); i++) {
        KThread *w = g_waiters[i];
        if (w->wait_kind != 3 || w->wait_cv != cv) continue;
        n++;
        if (reacquire(w)) { w->wait_kind = 0; wake(w, RC_OK); }
    }
    int left = 0;
    for (int i = 0; i < g_nwait; i++) if (g_waiters[i]->wait_kind == 3 && g_waiters[i]->wait_cv == cv) left = 1;
    if (!left && guest_ptr_ok(cv, 4)) st32(cv, 0);
    pthread_mutex_unlock(&g_rt.k);
    return RC_OK;
}

// ---- árbitro de endereços ----------------------------------------------------------------------------------------------------------
uint32_t svc_wait_for_address(uint64_t addr, uint32_t type, int32_t value, int64_t timeout) {
    if (addr & 3) return R_INVALID_ADDRESS;
    if (!guest_ptr_ok(addr, 4)) return R_INVALID_POINTER;
    KThread *t = k_current();
    pthread_mutex_lock(&g_rt.k);
    if (t->cancel) { t->cancel = 0; pthread_mutex_unlock(&g_rt.k); return R_CANCELLED; }
    int32_t cur = (int32_t)ld32(addr);
    int wait;
    switch (type) {
    case 0: wait = cur < value; break;                                     // WaitIfLessThan
    case 1:                                                                // DecrementAndWaitIfLessThan
        wait = 0;
        for (;;) {
            if (cur >= value) break;
            uint32_t e = (uint32_t)cur;
            if (cas32(addr, &e, (uint32_t)(cur - 1))) { wait = 1; break; }
            cur = (int32_t)e;
        }
        break;
    case 2: wait = cur == value; break;                                    // WaitIfEqual
    default: pthread_mutex_unlock(&g_rt.k); return R_INVALID_ENUM;
    }
    if (!wait) { pthread_mutex_unlock(&g_rt.k); return R_INVALID_STATE; }
    if (timeout == 0) { pthread_mutex_unlock(&g_rt.k); return R_TIMED_OUT; }
    t->wait_kind = 4; t->wait_addr = addr; t->woken = 0;
    wait_add(t);
    int r = k_sleep(t, timeout, 1);
    wait_del(t); t->wait_kind = 0;
    pthread_mutex_unlock(&g_rt.k);
    if (r == 2) { t->cancel = 0; return R_CANCELLED; }
    return r == 1 ? R_TIMED_OUT : RC_OK;
}

uint32_t svc_signal_to_address(uint64_t addr, uint32_t type, int32_t value, int32_t count) {
    if (addr & 3) return R_INVALID_ADDRESS;
    if (!guest_ptr_ok(addr, 4)) return R_INVALID_POINTER;
    pthread_mutex_lock(&g_rt.k);
    int waiting = 0;
    for (int i = 0; i < g_nwait; i++) if (g_waiters[i]->wait_kind == 4 && g_waiters[i]->wait_addr == addr) waiting++;
    if (type == 1 || type == 2) {                                         // ...IfEqual: muda o valor antes de acordar
        uint32_t e = (uint32_t)value, nv;
        if (type == 1) nv = (uint32_t)(value + 1);
        else if (count <= 0) nv = (uint32_t)(waiting > 0 ? value - 1 : value + 1);
        else nv = (uint32_t)(waiting == 0 ? value + 1 : waiting <= count ? value - 1 : value);
        if (!cas32(addr, &e, nv)) { pthread_mutex_unlock(&g_rt.k); return R_INVALID_STATE; }
    } else if (type != 0) { pthread_mutex_unlock(&g_rt.k); return R_INVALID_ENUM; }
    int n = 0;
    for (int i = 0; i < g_nwait && (count <= 0 || n < count); i++) {
        KThread *w = g_waiters[i];
        if (w->wait_kind == 4 && w->wait_addr == addr && !w->woken) { n++; wake(w, RC_OK); }
    }
    pthread_mutex_unlock(&g_rt.k);
    return RC_OK;
}

uint32_t svc_sleep_thread(int64_t ns) {
    if (ns <= 0) { sched_yield(); return RC_OK; }   // 0, -1, -2: ceder o núcleo
    struct timespec ts = { (time_t)(ns / 1000000000), (long)(ns % 1000000000) };
    while (nanosleep(&ts, &ts) && errno == EINTR) {}
    return RC_OK;
}
