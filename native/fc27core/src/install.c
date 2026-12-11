// Instalação transacional (a ideia do package_import.cpp do BOTW do Amaral, reescrita para o .nup do Peanuts Native):
//   <root>/current/   a instalação que funciona: game.nup, ident.tsv, COMPLETE e, ao lado do .nup, o que o Peanuts prepara dele
//                     (<title ID>-work/: código reescrito e biblioteca de shaders; android-pack/)
//   <root>/staging/   a importação em curso (game.nup, ident.tsv); só vira current/ com COMPLETE gravado e sincronizado
//   <root>/previous/  a instalação anterior, só durante a troca
// Cancelamento, falta de espaço, falha ou app morto antes do COMPLETE deixam current/ intacta. A troca é feita por renomeações no mesmo
// sistema de arquivos; fc27_install_recover termina (ou desfaz) uma troca interrompida, e cada passo pode ser refeito.
// Saves não moram aqui (o Peanuts guarda em files/saves/<title ID>), então nenhuma troca de update os toca.
#include "fc27.h"
#include "fc27_err.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

void fc27_rm_tree(const char *path);   // ident.c

const char *const fc27_cache_dirs[] = { "0100C49025D3E000-work", "android-pack", "fc27-cache", NULL };

static void path2(char *out, size_t cap, const char *a, const char *b) { snprintf(out, cap, "%s/%s", a, b); }
static int exists(const char *p) { struct stat st; return !lstat(p, &st); }

static int fsync_path(const char *p, int dir) {
    int fd = open(p, dir ? O_RDONLY | O_DIRECTORY : O_RDONLY);
    if (fd < 0) return -1;
    int rc = fsync(fd); close(fd);
    return rc;
}

static int write_synced(const char *path, const char *text) {
    char tmp[1200]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return fc27_fail("%s: %s", tmp, strerror(errno));
    size_t n = strlen(text), off = 0;
    while (off < n) { ssize_t w = write(fd, text + off, n - off); if (w <= 0) { int e = errno; close(fd); unlink(tmp); return fc27_fail("%s: %s", tmp, strerror(e)); } off += (size_t)w; }
    if (fsync(fd) || close(fd)) { unlink(tmp); return fc27_fail("%s: fsync falhou: %s", tmp, strerror(errno)); }
    if (rename(tmp, path)) { int e = errno; unlink(tmp); return fc27_fail("%s: %s", path, strerror(e)); }
    return 0;
}

int fc27_space_check(const char *dir, uint64_t content, Fc27Space *o) {
    struct statvfs v;
    memset(o, 0, sizeof *o);
    if (statvfs(dir, &v)) return fc27_fail("não foi possível medir o espaço livre em %s: %s", dir, strerror(errno));
    o->free_bytes = (uint64_t)v.f_bavail * (uint64_t)v.f_frsize;
    uint64_t pct = content / 50, margin = pct > (512ull << 20) ? pct : (512ull << 20);
    o->margin_bytes = margin;
    if (!fc27_add_ok(content, margin, &o->need_bytes)) o->need_bytes = UINT64_MAX;
    if (o->free_bytes < o->need_bytes)
        return fc27_fail("Espaço insuficiente: a importação precisa de %.2f GiB (%.2f GiB do jogo + %.2f GiB de margem) e há %.2f GiB livres. "
                         "A instalação atual foi preservada.", o->need_bytes / 1073741824.0, content / 1073741824.0, margin / 1073741824.0,
                         o->free_bytes / 1073741824.0);
    return 0;
}

static int complete(const char *dir) {
    char p[1100];
    path2(p, sizeof p, dir, "COMPLETE"); if (!exists(p)) return 0;
    path2(p, sizeof p, dir, "ident.tsv"); if (!exists(p)) return 0;
    path2(p, sizeof p, dir, "game.nup"); return exists(p);
}

int fc27_install_ready(const char *root, Fc27Ident *id) {
    char cur[1100]; path2(cur, sizeof cur, root, "current");
    if (!complete(cur)) return 0;
    if (id) { char p[1200]; path2(p, sizeof p, cur, "ident.tsv"); if (fc27_ident_read_tsv(p, id)) return 0; }
    return 1;
}

// Termina uma troca: staging/ (completa) vira current/; os caches de previous/ vêm junto se a build do main é a mesma, senão são descartados.
static int finish_swap(const char *root, int *invalidated, char *what, size_t cap) {
    char cur[1100], stg[1100], prv[1100];
    path2(cur, sizeof cur, root, "current"); path2(stg, sizeof stg, root, "staging"); path2(prv, sizeof prv, root, "previous");
    if (invalidated) *invalidated = 0;
    if (exists(stg) && complete(stg)) {
        if (exists(cur)) {
            if (exists(prv)) fc27_rm_tree(prv);
            if (rename(cur, prv)) return fc27_fail("não foi possível afastar a instalação atual: %s", strerror(errno));
        }
        if (rename(stg, cur)) {
            int e = errno;
            if (!exists(cur) && exists(prv)) rename(prv, cur);   // devolve a anterior
            return fc27_fail("não foi possível promover a nova instalação: %s", strerror(e));
        }
        fsync_path(root, 1);
        if (what) snprintf(what, cap, "instalação nova promovida");
    }
    if (exists(prv)) {
        Fc27Ident a, b; char pa[1200], pb[1200];
        path2(pa, sizeof pa, prv, "ident.tsv"); path2(pb, sizeof pb, cur, "ident.tsv");
        int same = !fc27_ident_read_tsv(pa, &a) && !fc27_ident_read_tsv(pb, &b) && a.main_build[0] && !strcmp(a.main_build, b.main_build);
        for (int i = 0; fc27_cache_dirs[i]; i++) {
            char from[1200], to[1200]; path2(from, sizeof from, prv, fc27_cache_dirs[i]); path2(to, sizeof to, cur, fc27_cache_dirs[i]);
            if (!exists(from)) continue;
            if (same && !exists(to)) { if (rename(from, to)) return fc27_fail("cache %s não foi mantido: %s", fc27_cache_dirs[i], strerror(errno)); }
            else if (invalidated) (*invalidated)++;
        }
        fc27_rm_tree(prv);
        fsync_path(root, 1);
        if (what && !*what) snprintf(what, cap, "instalação anterior removida");
    }
    return 0;
}

int fc27_install_recover(const char *root, char *what, size_t cap) {
    if (what && cap) what[0] = 0;
    char stg[1100]; path2(stg, sizeof stg, root, "staging");
    if (exists(stg) && !complete(stg)) {
        fc27_rm_tree(stg);
        if (what) snprintf(what, cap, "importação interrompida descartada; instalação atual mantida");
        char tmp[1100]; path2(tmp, sizeof tmp, root, "tmp"); fc27_rm_tree(tmp);
        return 0;
    }
    return finish_swap(root, NULL, what, cap);
}

int fc27_install_begin(const char *root) {
    char what[160];
    if (mkdir(root, 0755) && errno != EEXIST) return fc27_fail("%s: %s", root, strerror(errno));
    if (fc27_install_recover(root, what, sizeof what)) return -1;
    char stg[1100], tmp[1100]; path2(stg, sizeof stg, root, "staging"); path2(tmp, sizeof tmp, root, "tmp");
    fc27_rm_tree(stg); fc27_rm_tree(tmp);
    if (mkdir(stg, 0755) || mkdir(tmp, 0755)) return fc27_fail("não foi possível criar a área temporária em %s: %s", root, strerror(errno));
    return 0;
}

int fc27_install_abort(const char *root) {
    char stg[1100], tmp[1100]; path2(stg, sizeof stg, root, "staging"); path2(tmp, sizeof tmp, root, "tmp");
    fc27_rm_tree(stg); fc27_rm_tree(tmp);
    return 0;
}

int fc27_install_commit(const char *root, const Fc27Ident *id, int *invalidated) {
    char stg[1100], p[1200];
    path2(stg, sizeof stg, root, "staging");
    path2(p, sizeof p, stg, "game.nup");
    if (!exists(p)) return fc27_fail("staging sem game.nup: nada a instalar");
    if (fsync_path(p, 0)) return fc27_fail("game.nup: fsync falhou: %s", strerror(errno));
    char tsv[4096]; if (fc27_ident_tsv(id, tsv, sizeof tsv) < 0) return -1;
    path2(p, sizeof p, stg, "ident.tsv"); if (write_synced(p, tsv)) return -1;
    path2(p, sizeof p, stg, "COMPLETE"); if (write_synced(p, "1\n")) return -1;
    fsync_path(stg, 1);
    char what[160] = "";
    if (finish_swap(root, invalidated, what, sizeof what)) return -1;
    char tmp[1100]; path2(tmp, sizeof tmp, root, "tmp"); fc27_rm_tree(tmp);
    return 0;
}
