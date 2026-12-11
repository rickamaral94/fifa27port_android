// fc27: a ferramenta de linha de comando do FC 27 Amaral (PC, ARM64 Linux ou adb shell). Os mesmos passos do app:
//   fc27 identify --keys prod.keys [--title-keys title.keys] --base base.nsp [--update update.nsp]
//   fc27 prepare  --keys … --base … [--update …] --root <pasta>        (identifica, extrai o ExeFS e recompila: <pasta>/current)
//   fc27 recomp   [--traps 1|2] <módulo.nso|.nro> <saída.fx> [nome]
//   fc27 install-test <pasta> <main.nso> [--traps 1|2]                (uma instalação mínima com só o main, para os testes do runtime)
//   fc27 run      <pasta current> [--timeout ms] [--continue] [--log arquivo] [--keys … --base … --update …]   (só ARM64)
#include "fc27.h"
#ifdef FC27_HAVE_RT
#include "fc27rt.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *arg(int argc, char **argv, const char *name) {
    for (int i = 0; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
    return NULL;
}
static int __attribute__((unused)) flag(int argc, char **argv, const char *name) { for (int i = 0; i < argc; i++) if (!strcmp(argv[i], name)) return 1; return 0; }

static int progress(void *ctx, int stage, uint64_t done, uint64_t total) {
    (void)ctx;
    static const char *names[] = { "identificar", "extrair", "recompilar" };
    static int last = -1; static uint64_t lastpct = 101;
    uint64_t pct = total ? done * 100 / total : 0;
    if (stage != last || pct / 10 != lastpct / 10) { fprintf(stderr, "  %s: %llu%%\n", names[stage % 3], (unsigned long long)pct); last = stage; lastpct = pct; }
    return 0;
}

static int cmd_identify(int argc, char **argv, int prepare) {
    Fc27Inputs in = { arg(argc, argv, "--keys"), arg(argc, argv, "--title-keys"), arg(argc, argv, "--base"), arg(argc, argv, "--update") };
    if (!in.prod_keys || !in.base) { fprintf(stderr, "faltou --keys e/ou --base\n"); return 2; }
    Fc27Ident id;
    int rc;
    if (prepare) {
        const char *root = arg(argc, argv, "--root");
        if (!root) { fprintf(stderr, "faltou --root\n"); return 2; }
        int inval = 0;
        rc = fc27_prepare(&in, root, progress, NULL, &id, &inval);
        if (rc) { fprintf(stderr, "preparação falhou: %s\n", fc27_last_error()); return 1; }
        if (inval) printf("caches invalidados: %d\n", inval);
    } else {
        rc = fc27_identify(&in, &id);
        if (rc) { fprintf(stderr, "identificação falhou: %s\n", fc27_last_error()); return 1; }
    }
    char tsv[4096]; fc27_ident_tsv(&id, tsv, sizeof tsv);
    fputs(tsv, stdout);
    printf("\n%s\n", id.message);
    return id.verdict >= FC27_ID_MISMATCH ? 3 : 0;
}

static int cmd_recomp(int argc, char **argv) {
    const char *t = arg(argc, argv, "--traps");
    if (t) fc27_recomp_force_traps = atoi(t);
    const char *pos[3]; int np = 0;
    for (int i = 2; i < argc && np < 3; i++) { if (!strcmp(argv[i], "--traps")) { i++; continue; } pos[np++] = argv[i]; }
    if (np < 2) { fprintf(stderr, "uso: fc27 recomp [--traps 1|2] <módulo> <saída.fx> [nome]\n"); return 2; }
    uint8_t *p; size_t n;
    if (fc27_read_file(pos[0], &p, &n, (size_t)1 << 31)) { fprintf(stderr, "%s\n", fc27_last_error()); return 1; }
    char rep[4096];
    const char *name = np > 2 ? pos[2] : "main";
    int rc = fc27_recomp(p, n, name, pos[1], rep, sizeof rep);
    free(p);
    if (rc) { fprintf(stderr, "recompilação falhou: %s\n", fc27_last_error()); return 1; }
    fputs(rep, stdout);
    return 0;
}

static int cmd_install_test(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "uso: fc27 install-test <pasta> <main.nso> [--traps 1|2]\n"); return 2; }
    const char *t = arg(argc, argv, "--traps");
    if (t) fc27_recomp_force_traps = atoi(t);
    uint8_t *p; size_t n;
    if (fc27_read_file(argv[3], &p, &n, (size_t)1 << 30)) { fprintf(stderr, "%s\n", fc27_last_error()); return 1; }
    char rep[4096];
    int rc = fc27_install_test_module(p, n, argv[2], rep, sizeof rep);
    free(p);
    if (rc) { fprintf(stderr, "%s\n", fc27_last_error()); return 1; }
    fputs(rep, stdout);
    return 0;
}

#ifdef FC27_HAVE_RT
static int cmd_run(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "uso: fc27 run <pasta> [--timeout ms] [--continue] [--log arquivo]\n"); return 2; }
    Fc27RtConfig c; memset(&c, 0, sizeof c);
    c.install_dir = argv[2];
    c.log_path = arg(argc, argv, "--log");
    c.prod_keys = arg(argc, argv, "--keys"); c.title_keys = arg(argc, argv, "--title-keys");
    c.base = arg(argc, argv, "--base"); c.update = arg(argc, argv, "--update");
    c.stop_at_missing = !flag(argc, argv, "--continue");
    const char *t = arg(argc, argv, "--timeout");
    c.timeout_ms = t ? (uint32_t)atoi(t) : 60000;
    const char *r = arg(argc, argv, "--reserve-gib");
    c.reserve_bytes = r ? (uint64_t)atoi(r) << 30 : 0;
    Fc27RtResult res;
    int st = fc27rt_boot(&c, &res);
    char txt[2048]; fc27rt_result_text(&res, txt, sizeof txt);
    printf("%s\n", txt);
    fflush(stdout);
    _Exit(st < 0 ? 10 : st);   // threads do guest podem continuar paradas: sai sem esperar por elas
}
#endif

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "uso: fc27 identify|prepare|recomp|install-test|run …\n");
        return 2;
    }
    const char *c = argv[1];
    if (!strcmp(c, "identify")) return cmd_identify(argc, argv, 0);
    if (!strcmp(c, "prepare")) return cmd_identify(argc, argv, 1);
    if (!strcmp(c, "recomp")) return cmd_recomp(argc, argv);
    if (!strcmp(c, "install-test")) return cmd_install_test(argc, argv);
#ifdef FC27_HAVE_RT
    if (!strcmp(c, "run")) return cmd_run(argc, argv);
#else
    if (!strcmp(c, "run")) { fprintf(stderr, "o runtime só existe na build ARM64\n"); return 2; }
#endif
    fprintf(stderr, "comando desconhecido: %s\n", c);
    return 2;
}
