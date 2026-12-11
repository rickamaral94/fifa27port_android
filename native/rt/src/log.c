// Log do runtime, marcos do boot, o registro do primeiro ausente e a parada do guest.
#include "rt.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#ifdef FC27_LOGCAT
#include <android/log.h>
#endif

static pthread_mutex_t g_logm = PTHREAD_MUTEX_INITIALIZER;
static FILE *g_logf;
static struct timespec g_t0;

static pthread_mutex_t g_dm = PTHREAD_MUTEX_INITIALIZER;   // fim do boot (separada da trava do kernel: rt_stop pode vir de um sinal)
static pthread_cond_t g_dcv;
static int g_done;

void rt_log_open(const char *path) {
    clock_gettime(CLOCK_MONOTONIC, &g_t0);
    pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&g_dcv, &ca); pthread_condattr_destroy(&ca);
    g_done = 0;
    if (path) g_logf = fopen(path, "a");
}
void rt_log_close(void) { pthread_mutex_lock(&g_logm); if (g_logf) fclose(g_logf); g_logf = NULL; pthread_mutex_unlock(&g_logm); }

static void vlog(const char *tag, const char *fmt, va_list ap) {
    char msg[1024];
    vsnprintf(msg, sizeof msg, fmt, ap);
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    double s = (double)(t.tv_sec - g_t0.tv_sec) + (double)(t.tv_nsec - g_t0.tv_nsec) / 1e9;
    KThread *k = k_current();
    pthread_mutex_lock(&g_logm);
    fprintf(stderr, "[%9.3f] [%s] %s%s%s\n", s, k ? k->name : "host", tag, tag[0] ? " " : "", msg);
    if (g_logf) { fprintf(g_logf, "[%9.3f] [%s] %s%s%s\n", s, k ? k->name : "host", tag, tag[0] ? " " : "", msg); fflush(g_logf); }
#ifdef FC27_LOGCAT
    __android_log_print(ANDROID_LOG_INFO, "fc27rt", "%s%s%s", tag, tag[0] ? " " : "", msg);
#endif
    pthread_mutex_unlock(&g_logm);
}

void rt_log(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vlog("", fmt, ap); va_end(ap); }

void rt_milestone(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char m[256]; vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    if (g_rt.res) snprintf(g_rt.res->milestone, sizeof g_rt.res->milestone, "%s", m);
    rt_log("MARCO %s", m);
}

void rt_where(uint64_t pc, char *out, size_t cap) {
    for (int i = 0; i < g_rt.nmods; i++) {
        const FxModule *m = &g_rt.mods[i];
        if (pc >= m->mod_base && pc < m->mod_base + m->mod_size) { snprintf(out, cap, "%s+0x%llx", m->name, (unsigned long long)(pc - m->mod_base)); return; }
        if (pc >= m->base && pc < m->base + m->image_size) { snprintf(out, cap, "%s(ilha)+0x%llx", m->name, (unsigned long long)(pc - m->base)); return; }
    }
    snprintf(out, cap, "0x%llx (fora dos módulos)", (unsigned long long)pc);
}

static void guest_where(char *out, size_t cap) {
    KThread *t = k_current();
    if (!t) { snprintf(out, cap, "runtime"); return; }
    char w[96]; rt_where(t->ctx.x[30], w, sizeof w);
    snprintf(out, cap, "thread %s, chamado de %s", t->name, w);
}

void rt_missing(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char m[160]; vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_dm);
    int first = g_rt.res && !g_rt.res->first_missing[0];
    if (first) {
        snprintf(g_rt.res->first_missing, sizeof g_rt.res->first_missing, "%s", m);
        guest_where(g_rt.res->where, sizeof g_rt.res->where);
    }
    int seen = 0;
    for (int i = 0; i < g_rt.nmissing_seen; i++) if (!strncmp(g_rt.missing_seen[i], m, 63)) seen = 1;
    if (!seen && g_rt.nmissing_seen < 64) snprintf(g_rt.missing_seen[g_rt.nmissing_seen++], 64, "%s", m);
    pthread_mutex_unlock(&g_dm);
    if (!seen) { char w[160]; guest_where(w, sizeof w); rt_log("AUSENTE %s (%s)", m, w); }
    if (g_rt.cfg.stop_at_missing) rt_stop(FC27RT_MISSING, "parou no primeiro ausente: %s", m);
}

int rt_is_done(void) { return __atomic_load_n(&g_done, __ATOMIC_ACQUIRE); }

void rt_finish(int status, const char *why) {
    pthread_mutex_lock(&g_dm);
    if (!g_done) {
        if (g_rt.res) {
            g_rt.res->status = status;
            if (status != FC27RT_MISSING && status != FC27RT_EXITED && !g_rt.res->where[0]) guest_where(g_rt.res->where, sizeof g_rt.res->where);
        }
        __atomic_store_n(&g_done, 1, __ATOMIC_RELEASE);
        pthread_cond_broadcast(&g_dcv);
        pthread_mutex_unlock(&g_dm);
        rt_log("FIM (%d): %s", status, why);
        return;
    }
    pthread_mutex_unlock(&g_dm);
}

void rt_stop(int status, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char m[256]; vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    rt_finish(status, m);
    KThread *t = k_current();
    if (t) { t->exited = 1; siglongjmp(t->exit_jmp, 1); }
    pthread_exit(NULL);
}

// O boot espera aqui. 0: terminou; 1: prazo.
int rt_wait_done(uint32_t timeout_ms) {
    struct timespec dl; clock_gettime(CLOCK_MONOTONIC, &dl);
    if (timeout_ms) { uint64_t ns = (uint64_t)dl.tv_nsec + (uint64_t)timeout_ms * 1000000ull; dl.tv_sec += (time_t)(ns / 1000000000ull); dl.tv_nsec = (long)(ns % 1000000000ull); }
    pthread_mutex_lock(&g_dm);
    int r = 0;
    while (!g_done) {
        if (!timeout_ms) pthread_cond_wait(&g_dcv, &g_dm);
        else if (pthread_cond_timedwait(&g_dcv, &g_dm, &dl) == ETIMEDOUT && !g_done) { r = 1; break; }
    }
    pthread_mutex_unlock(&g_dm);
    return r;
}

// Depois do fim, uma thread do guest que ainda entra no kernel fica parada aqui para sempre.
void rt_park_if_done(void) {
    if (!rt_is_done()) return;
    KThread *t = k_current();
    if (t) { t->exited = 1; siglongjmp(t->exit_jmp, 1); }
}
