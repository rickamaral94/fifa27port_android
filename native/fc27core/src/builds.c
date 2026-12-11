// Builds conhecidas do FC 27 de Switch 1. São só fatos de identificação: versão do CNMT do update e build IDs dos módulos.
// Fonte de cada linha: data/fc27_builds.tsv (perfil público 0100C49025D3E000 do Peanuts Native, que listou essas builds; nada do código dele).
// Uma build fora desta lista é identificada e registrada do mesmo jeito; a lista só dá o nome de exibição e o aviso de base sem update.
#include "fc27.h"
#include <string.h>

static const Fc27Build k_builds[] = {
    { 393216, "1.8d.310c", "a48c0de3bc353efa0e4d359bde05ef24", "fed212d6e0963706f9f4b16ea5d65879", "update v393216" },
    { 458752, "1.8d.6523", "570dc9f1750fa7ea9df20b95b482d039", "fed212d6e0963706f9f4b16ea5d65879", "update v458752" },
    { 524288, "1.8d.f570", "464512b32a94dd3b6517a5b5d711d0d0", "fed212d6e0963706f9f4b16ea5d65879", "update v524288" },
    { 655360, "1.8f.2caf", "731ae9feaa0c8856657f5123951cf2d2", "fed212d6e0963706f9f4b16ea5d65879", "update v655360" },
};

int fc27_builds(const Fc27Build **out) { *out = k_builds; return (int)(sizeof k_builds / sizeof k_builds[0]); }
const Fc27Build *fc27_build_by_main(const char *m) {
    for (size_t i = 0; m && i < sizeof k_builds / sizeof k_builds[0]; i++) if (!strcmp(k_builds[i].main_build, m)) return &k_builds[i];
    return NULL;
}
const Fc27Build *fc27_build_by_version(uint32_t v) {
    for (size_t i = 0; i < sizeof k_builds / sizeof k_builds[0]; i++) if (k_builds[i].version == v) return &k_builds[i];
    return NULL;
}
