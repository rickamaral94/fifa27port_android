// Sinais: os sites que nenhuma ilha alcança (BRK #FX_BRK_TRAP) são emulados aqui; BRK #FX_BRK_SVCRET encerra um svc emulado; falhas de
// memória, instruções inválidas e BRK do próprio jogo encerram o boot com o lugar exato (módulo+offset).
//
// O handler entra por um trampolim em assembly que troca x18 para o do host (o guest usa x18 livremente; o Android o reserva). Na volta do
// sinal o kernel restaura todos os registradores do contexto salvo, então o x18 do guest volta intacto.
#include "rt.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <ucontext.h>

void fc27_trap_svc(void);
void fc27_sig_entry(int sig, siginfo_t *si, void *uc);

__asm__(
    "    .text\n"
    "    .p2align 4\n"
    "    .global fc27_sig_entry\n"
    "    .type fc27_sig_entry, %function\n"
    "fc27_sig_entry:\n"
    "    mrs  x9, tpidr_el0\n"
    "    ldr  x9, [x9, #16]\n"
    "    cbz  x9, 1f\n"
    "    ldr  x18, [x9, #0x328]\n"            // KThread.ctx.host_x18 = 0x200 + 0x128
    "1:  b    fc27_sig_c\n"
    "    .size fc27_sig_entry, . - fc27_sig_entry\n");

static const FxModule *module_at(uint64_t pc) {
    for (int i = 0; i < g_rt.nmods; i++)
        if (pc >= g_rt.mods[i].base && pc < g_rt.mods[i].base + g_rt.mods[i].image_size) return &g_rt.mods[i];
    return NULL;
}

static const char *sig_name(int s) {
    switch (s) { case SIGSEGV: return "SIGSEGV"; case SIGBUS: return "SIGBUS"; case SIGILL: return "SIGILL"; case SIGTRAP: return "SIGTRAP"; case SIGFPE: return "SIGFPE"; }
    return "sinal";
}

static void fatal(int sig, siginfo_t *si, ucontext_t *uc, int status, const char *what) {
    uint64_t pc = uc->uc_mcontext.pc;
    char w[96]; rt_where(pc, w, sizeof w);
    if (g_rt.res && !g_rt.res->where[0]) snprintf(g_rt.res->where, sizeof g_rt.res->where, "%s", w);
    KThread *t = k_current();
    if (!t || !module_at(pc)) {
        // falha no próprio runtime (ou fora de qualquer thread do guest): não há como seguir
        char m[200]; snprintf(m, sizeof m, "%s no runtime em %s (endereço 0x%llx)", sig_name(sig), w, (unsigned long long)(uintptr_t)si->si_addr);
        rt_finish(t ? FC27RT_GUEST_FAULT : FC27RT_ERROR, m);
        if (t) { t->exited = 1; siglongjmp(t->exit_jmp, 1); }
        signal(sig, SIG_DFL);
        return;
    }
    rt_log("%s em %s: x0=%llx x1=%llx x2=%llx x30=%llx sp=%llx", what, w, (unsigned long long)uc->uc_mcontext.regs[0],
           (unsigned long long)uc->uc_mcontext.regs[1], (unsigned long long)uc->uc_mcontext.regs[2],
           (unsigned long long)uc->uc_mcontext.regs[30], (unsigned long long)uc->uc_mcontext.sp);
    rt_stop(status, "%s %s em %s (endereço 0x%llx)", sig_name(sig), what, w, (unsigned long long)(uintptr_t)si->si_addr);
}

void fc27_sig_c(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = ucv;
    uint64_t pc = uc->uc_mcontext.pc;
    KThread *t = k_current();
    if (sig == SIGTRAP && t && pc == (uint64_t)(uintptr_t)&fc27_trap_svc + 4 && t->trap_resume) {   // BRK #FX_BRK_SVCRET
        uint64_t *r = (uint64_t *)uc->uc_mcontext.regs;
        uint64_t *f = (uint64_t *)(uintptr_t)uc->uc_mcontext.sp;
        r[16] = f[0]; r[30] = f[1];
        uc->uc_mcontext.sp += 16;
        uc->uc_mcontext.pc = t->trap_resume;
        t->trap_resume = 0;
        return;
    }
    if (sig == SIGTRAP && t && guest_ptr_ok(pc, 4)) {
        uint32_t insn; memcpy(&insn, (void *)(uintptr_t)pc, 4);
        if ((insn & 0xFFE0001Fu) == 0xD4200000u) {
            uint32_t imm = (insn >> 5) & 0xFFFF;
            const FxModule *m = module_at(pc);
            if (imm == FX_BRK_TRAP && m && pc >= m->mod_base) {
                const FxTrap *tr = fx_find_trap(m, (uint32_t)(pc - m->mod_base));
                if (tr) {
                    uint64_t *r = (uint64_t *)uc->uc_mcontext.regs;
                    switch (tr->kind) {
                    case FX_SITE_TLSRO: if (tr->reg != 31) r[tr->reg] = (uint64_t)(uintptr_t)t->tls; uc->uc_mcontext.pc = pc + 4; return;
                    case FX_SITE_UTLS_READ: if (tr->reg != 31) r[tr->reg] = t->ctx.utls; uc->uc_mcontext.pc = pc + 4; return;
                    case FX_SITE_UTLS_WRITE: t->ctx.utls = tr->reg == 31 ? 0 : r[tr->reg]; uc->uc_mcontext.pc = pc + 4; return;
                    case FX_SITE_SVC: {
                        // o mesmo quadro que o stub monta: [sp]=x17, [sp+16]=x16, [sp+24]=x30
                        uint64_t sp = uc->uc_mcontext.sp - 32;
                        uint64_t *f = (uint64_t *)(uintptr_t)sp;
                        f[0] = r[17]; f[1] = 0; f[2] = r[16]; f[3] = r[30];
                        uc->uc_mcontext.sp = sp;
                        r[16] = tr->imm;
                        t->trap_resume = pc + 4;
                        uc->uc_mcontext.pc = (uint64_t)(uintptr_t)&fc27_trap_svc;
                        return;
                    }
                    }
                }
            }
            char what[48]; snprintf(what, sizeof what, "BRK #0x%x do jogo", imm);
            fatal(sig, si, uc, FC27RT_GUEST_BREAK, what);
            return;
        }
    }
    fatal(sig, si, uc, FC27RT_GUEST_FAULT, sig == SIGILL ? "instrução inválida" : "falha de memória");
}

int trap_install(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = fc27_sig_entry;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    int sigs[] = { SIGTRAP, SIGSEGV, SIGBUS, SIGILL, SIGFPE };
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) if (sigaction(sigs[i], &sa, NULL)) return -1;
    return 0;
}

void trap_thread_init(void) {
    stack_t ss;
    ss.ss_size = 256 * 1024;
    ss.ss_sp = mmap(NULL, ss.ss_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ss.ss_flags = 0;
    if (ss.ss_sp != MAP_FAILED) sigaltstack(&ss, NULL);
}
