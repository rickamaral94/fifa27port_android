// Boot: carrega os .fx do jogo na ordem do ExeFS (rtld, main, subsdk*, sdk), cria a thread principal como o loader do Horizon cria
// (entrada no primeiro módulo, x0 = 0, x1 = handle da thread, pilha do tamanho pedido no main.npdm) e espera o fim: ExitProcess, o
// primeiro ausente, um break ou uma falha do jogo, ou o prazo.
#include "rt.h"
#include "fc27.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

Rt g_rt;

static int fail_boot(Fc27RtResult *res, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int fail_boot(Fc27RtResult *res, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(res->milestone, sizeof res->milestone, fmt, ap);
    va_end(ap);
    res->status = FC27RT_ERROR;
    rt_log("ERRO: %s", res->milestone);
    return FC27RT_ERROR;
}

int fc27rt_boot(const Fc27RtConfig *cfg, Fc27RtResult *res) {
    static int booted;
    memset(res, 0, sizeof *res);
    if (booted) { snprintf(res->milestone, sizeof res->milestone, "o runtime só inicia uma vez por processo"); res->status = FC27RT_ERROR; return FC27RT_ERROR; }
    booted = 1;
    memset(&g_rt, 0, sizeof g_rt);
    g_rt.cfg = *cfg;
    g_rt.res = res;
    g_rt.trace = getenv("FC27RT_TRACE") && *getenv("FC27RT_TRACE") == '1';
    pthread_mutex_init(&g_rt.k, NULL);
    rt_log_open(cfg->log_path);
    rt_log("fc27rt: boot de %s", cfg->install_dir);
    char hc[512]; fc27rt_host_check(hc, sizeof hc); rt_log("%s", hc);

    char path[1024];
    Fc27Ident id;
    snprintf(path, sizeof path, "%s/ident.tsv", cfg->install_dir);
    if (fc27_ident_read_tsv(path, &id)) return fail_boot(res, "ident.tsv ilegível (%s): prepare o jogo de novo", fc27_last_error());
    rt_log("jogo: %s (versão %s, main %s, sdk %s), %d módulos", id.npdm_name, id.display, id.main_build, id.sdk_build, id.module_count);

    if (mem_init(cfg->reserve_bytes)) return fail_boot(res, "não deu para reservar o espaço de endereços do guest");
    rt_log("espaço do guest: 0x%llx (+%llu GiB)", (unsigned long long)g_rt.as_base, (unsigned long long)(g_rt.as_size >> 30));
    if (trap_install()) return fail_boot(res, "não deu para instalar os handlers de sinais");
    trap_thread_init();
    services_init();

    for (int i = 0; i < id.module_count && g_rt.nmods < 16; i++) {
        char err[512];
        snprintf(path, sizeof path, "%s/fx/%s.fx", cfg->install_dir, id.modules[i]);
        FxModule *m = &g_rt.mods[g_rt.nmods];
        if (fx_load(path, m, err, sizeof err)) return fail_boot(res, "carregar %s: %s", id.modules[i], err);
        g_rt.nmods++;
        rt_log("módulo %s em 0x%llx (%llu MB, %u traps)", m->name, (unsigned long long)m->mod_base, (unsigned long long)(m->mod_size >> 20), m->ntraps);
    }
    if (!g_rt.nmods) return fail_boot(res, "nenhum módulo no ExeFS preparado");
    rt_milestone("%d módulos carregados", g_rt.nmods);
    if (!id.has_rtld)
        rt_log("aviso: o ExeFS não tem rtld; os módulos vão rodar sem vinculação dinâmica (a vinculação própria ainda não existe)");

    // pilha da thread principal no stack region (o loader do Horizon a mapeia como Stack)
    uint64_t ssz = id.main_stack ? id.main_stack : 0x100000;
    ssz = (ssz + FX_PAGE - 1) & ~(uint64_t)(FX_PAGE - 1);
    uint64_t sbase = g_rt.stack_base + g_rt.stack_size - ssz - 0x200000;
    if (mmap((void *)(uintptr_t)sbase, ssz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
        return fail_boot(res, "pilha da thread principal (%llu KB)", (unsigned long long)(ssz >> 10));
    mem_set(sbase, ssz, MS_STACK, 3, 0);

    KThread *t = thread_create(g_rt.mods[0].mod_base, 0, sbase + ssz, id.main_prio ? id.main_prio : 44, id.main_core, "main");
    if (!t) return fail_boot(res, "thread principal");
    g_rt.main_handle = t->handle;
    rt_milestone("%s: entrada", g_rt.mods[0].name);
    if (thread_start(t)) return fail_boot(res, "pthread da thread principal");

    if (rt_wait_done(cfg->timeout_ms)) rt_finish(FC27RT_TIMEOUT, "prazo do vigia");
    char sum[2048]; fc27rt_result_text(res, sum, sizeof sum);
    rt_log("%s", sum);
    rt_log_close();
    return res->status;
}

int fc27rt_result_text(const Fc27RtResult *r, char *out, int cap) {
    static const char *st[] = { "terminou (ExitProcess)", "parou no primeiro ausente", "break do jogo", "falha no código do jogo", "prazo" };
    const char *s = r->status >= 0 && r->status <= 4 ? st[r->status] : "erro antes do boot";
    return snprintf(out, (size_t)cap,
                    "resultado: %s\nmarco: %s\nprimeiro ausente: %s\nonde: %s\nsvcs: %llu, ipc: %llu, threads: %d\nserviços: %s",
                    s, r->milestone[0] ? r->milestone : "-", r->first_missing[0] ? r->first_missing : "-", r->where[0] ? r->where : "-",
                    (unsigned long long)r->svc_calls, (unsigned long long)r->ipc_calls, r->threads_created, r->services[0] ? r->services : "-");
}

int fc27rt_host_check(char *out, int cap) {
    uint64_t *tp, freq, a, b;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(a));
    struct timespec ts = { 0, 2000000 }; nanosleep(&ts, NULL);
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(b));
    long pg = sysconf(_SC_PAGESIZE);
    return snprintf(out, (size_t)cap, "host: página %ld, TLS_SLOT_APP %s, contador %llu Hz (Switch: 19200000)%s, andou %llu em 2 ms", pg,
                    tp[FX_TLS_SLOT_OFF / 8] ? "ocupado" : "livre", (unsigned long long)freq, freq == 19200000 ? "" : " — diferente: o tempo do jogo vai escalar",
                    (unsigned long long)(b - a));
}
