// Linha de comando para identificar uma cópia no PC ou num shell ARM64 (os arquivos ficam onde estão; nada é copiado):
//   fc27_identify_cli <prod.keys> <base.nsp> [update.nsp]
// Imprime o ident.tsv (sem chaves). Sai 0 se é o FC 27 de Switch 1 (build conhecida ou não), 2 se é outra coisa, 1 em erro.
#include "fc27.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "uso: %s <prod.keys> <base.nsp> [update.nsp]\n", argv[0]); return 1; }
    char work[] = "/tmp/fc27-ident-XXXXXX";
    if (!mkdtemp(work)) { perror("mkdtemp"); return 1; }
    Fc27Ident id;
    int rc = fc27_identify(argv[1], argv[2], argc > 3 ? argv[3] : NULL, work, &id);
    rmdir(work);
    char tsv[4096];
    if (fc27_ident_tsv(&id, tsv, sizeof tsv) > 0) fputs(tsv, stdout);
    if (rc) { fprintf(stderr, "erro: %s\n", fc27_last_error()); return 1; }
    return id.verdict <= FC27_ID_BASE_ONLY ? 0 : 2;
}
