// Identificação da cópia do jogador: título, plataforma, base e update, versão, build IDs de main/sdk, NPDM e o NRO do renderizador.
// Lê os pacotes com o libnximport do Peanuts Native: nximport_probe (CNMT), nximport_extract_exefs (só o ExeFS, para uma pasta temporária)
// e o leitor direto de RomFS (nximport_romfs_*), sem copiar os ~32 GB do RomFS.
#include "fc27.h"
#include "fc27_err.h"
#include "nximport.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fc27_profiles.h"   // gerado: k_builds, FC27_PROFILE_SOURCE

int fc27_builds(const Fc27Build **out) { *out = k_builds; return (int)(sizeof k_builds / sizeof k_builds[0]); }
const char *fc27_profile_source(void) { return FC27_PROFILE_SOURCE; }
const Fc27Build *fc27_build_by_main(const char *m) {
    for (size_t i = 0; m && i < sizeof k_builds / sizeof k_builds[0]; i++) if (!strcmp(k_builds[i].main_build, m)) return &k_builds[i];
    return NULL;
}
const Fc27Build *fc27_build_by_version(uint32_t v) {
    for (size_t i = 0; i < sizeof k_builds / sizeof k_builds[0]; i++) if (k_builds[i].version == v) return &k_builds[i];
    return NULL;
}

static void msg(Fc27Ident *id, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void msg(Fc27Ident *id, const char *fmt, ...) {
    size_t at = strlen(id->message);
    if (at >= sizeof id->message - 1) return;
    if (at) id->message[at++] = ' ';
    va_list ap; va_start(ap, fmt); vsnprintf(id->message + at, sizeof id->message - at, fmt, ap); va_end(ap);
}

void fc27_classify(Fc27Ident *id) {
    char want[17]; snprintf(want, sizeof want, "%016llX", (unsigned long long)FC27_TITLE_ID);
    id->fps_lock = 0;
    if (id->verdict == FC27_ID_ERROR) return;
    // Títulos de Switch 2 começam com 04 (o Peanuts e o Banana Native usam essa faixa para os jogos de Switch 2)
    if (!strncmp(id->base_tid, "04", 2)) {
        snprintf(id->platform, sizeof id->platform, "switch2");
        id->verdict = FC27_ID_SWITCH2;
        msg(id, "Este pacote é de Switch 2 (title ID %s). Este app roda a edição de Switch 1 do FC 27 (%s).", id->base_tid, want);
        return;
    }
    snprintf(id->platform, sizeof id->platform, "%s", id->base_tid[0] ? "switch1" : "?");
    if (strcmp(id->base_tid, want)) {
        id->verdict = FC27_ID_WRONG_GAME;
        msg(id, "O jogo-base escolhido tem o title ID %s%s%s; o FC 27 de Switch 1 é %s.", id->base_tid[0] ? id->base_tid : "(nenhum)",
            id->name[0] ? " — " : "", id->name, want);
        return;
    }
    if (id->has_update) {
        char upd_want[17]; snprintf(upd_want, sizeof upd_want, "%016llX", (unsigned long long)FC27_UPDATE_TITLE_ID);
        if (strcmp(id->update_tid, upd_want)) {
            id->verdict = FC27_ID_MISMATCH;
            msg(id, "O update escolhido (%s) não é do FC 27 (o update dele é %s).", id->update_tid, upd_want);
            return;
        }
    }
    const Fc27Build *b = id->main_build[0] ? fc27_build_by_main(id->main_build) : NULL;
    const Fc27Build *bv = fc27_build_by_version(id->has_update ? id->update_version : id->base_version);
    if (b) snprintf(id->display, sizeof id->display, "%s", b->display);
    else if (bv) snprintf(id->display, sizeof id->display, "%s", bv->display);
    else snprintf(id->display, sizeof id->display, "v%u", id->has_update ? id->update_version : id->base_version);
    if (!id->has_update) {
        id->verdict = b ? FC27_ID_OK : FC27_ID_BASE_ONLY;
        if (!b) msg(id, "Só o jogo-base (v%u, main %s): o perfil do Peanuts foi medido com updates (%s). O app prepara a base com o perfil genérico, a 30 fps; "
                        "o resultado pode ser diferente do publicado.", id->base_version, id->main_build[0] ? id->main_build : "?", "1.8d.6523, 1.8d.f570, 1.8f.2caf");
        return;
    }
    if (b) {
        id->fps_lock = b->fps_lock;
        id->verdict = FC27_ID_OK;
        if (bv && bv != b) msg(id, "Atenção: o CNMT diz v%u (%s) mas o main é o da %s; vale o main.", id->update_version, bv->display, b->display);
        if (id->sdk_build[0] && strcmp(id->sdk_build, b->sdk_build)) msg(id, "Atenção: o sdk (%s) difere do perfil (%s).", id->sdk_build, b->sdk_build);
        msg(id, "Build %s reconhecida (main %s). %s.", b->display, b->main_build, b->status);
    } else {
        id->verdict = FC27_ID_UNKNOWN_BUILD;
        msg(id, "Build desconhecida: update v%u, main %s, sdk %s. A identificação foi concluída e registrada; o app usa o perfil genérico "
                "(sem a linha de 60 fps, que é exclusiva de cada build) e o jogo fica a 30 fps.", id->update_version,
            id->main_build[0] ? id->main_build : "?", id->sdk_build[0] ? id->sdk_build : "?");
    }
}

static int read_file(const char *path, uint8_t **p, size_t *n, size_t max) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    *p = malloc(max); *n = *p ? fread(*p, 1, max, f) : 0;
    fclose(f);
    return *p ? 0 : -1;
}

static int find_exefs(const char *dir, int depth, char *out, size_t cap) {   // a primeira pasta "exefs" com um main dentro
    DIR *d = opendir(dir); if (!d) return -1;
    struct dirent *e; int rc = -1;
    while (rc && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st; if (stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        if (!strcmp(e->d_name, "exefs")) { char m[1100]; snprintf(m, sizeof m, "%s/main", p); if (!access(m, R_OK)) { snprintf(out, cap, "%s", p); rc = 0; } }
        else if (depth > 0) rc = find_exefs(p, depth - 1, out, cap);
    }
    closedir(d);
    return rc;
}

static void rm_tree(const char *path) {
    struct stat st;
    if (lstat(path, &st)) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) { struct dirent *e; while ((e = readdir(d))) { if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue; char p[1024]; snprintf(p, sizeof p, "%s/%s", path, e->d_name); rm_tree(p); } closedir(d); }
        rmdir(path);
    } else unlink(path);
}
void fc27_rm_tree(const char *path) { rm_tree(path); }

static void romfs_scan(Fc27Ident *id, const char *spec) {
    NxRomfs *r = nximport_romfs_open(spec);
    if (!r) { msg(id, "RomFS não lido (%s).", nximport_last_error()); return; }
    uint64_t n = nximport_romfs_count(r), pool = 0;
    const NxRomfsEnt *e = nximport_romfs_entries(r);
    const char *names = nximport_romfs_names(r, &pool);
    size_t want = strlen(FC27_NRO_NAME);
    for (uint64_t i = 0; i < n; i++) {
        if (e[i].is_dir || (uint64_t)e[i].name_off + e[i].name_len > pool) continue;
        const char *nm = names + e[i].name_off;
        if (e[i].name_len >= 4 && !memcmp(nm + e[i].name_len - 4, ".nrr", 4)) id->nrr_count++;
        if (e[i].name_len == want && !memcmp(nm, FC27_NRO_NAME, want) && !id->nro_found) {
            uint8_t head[0x80];
            if (nximport_romfs_read(r, i, 0, head, sizeof head) == (int64_t)sizeof head) {
                Fc27Nro nro;
                if (!fc27_nro_parse(head, sizeof head, &nro)) {
                    id->nro_found = 1; snprintf(id->nro_build, sizeof id->nro_build, "%s", nro.build_hex);
                    id->nro_size = e[i].size; snprintf(id->nro_path, sizeof id->nro_path, "%s", FC27_NRO_NAME);
                } else msg(id, "%s existe no RomFS mas não tem cabeçalho NRO0.", FC27_NRO_NAME);
            }
        }
    }
    nximport_romfs_close(r);
}

int fc27_identify(const char *keys, const char *base, const char *update, const char *work, Fc27Ident *id) {
    memset(id, 0, sizeof *id);
    snprintf(id->platform, sizeof id->platform, "?");
    if (nximport_keys(keys)) {
        id->verdict = FC27_ID_ERROR; msg(id, "Chaves: %s", nximport_last_error());
        return fc27_fail("%s", id->message);
    }
    NxImportInfo info[16]; int cnt = 0;
    if (nximport_probe(base, info, 16, &cnt)) {
        id->verdict = FC27_ID_ERROR; msg(id, "Jogo-base ilegível: %s", nximport_last_error());
        return fc27_fail("%s", id->message);
    }
    int got_base = 0;
    for (int i = 0; i < cnt; i++) {
        if (info[i].kind == 0 && !got_base) {
            got_base = 1; snprintf(id->base_tid, sizeof id->base_tid, "%s", info[i].title_id); id->base_version = info[i].version;
            snprintf(id->name, sizeof id->name, "%s", info[i].name); id->content_size += info[i].size;
        } else if (info[i].kind == 1 && !update) {   // pacote com base + update juntos
            id->has_update = 1; snprintf(id->update_tid, sizeof id->update_tid, "%s", info[i].title_id); id->update_version = info[i].version; id->content_size += info[i].size;
        }
    }
    for (char *c = id->base_tid; *c; c++) if (*c >= 'a' && *c <= 'f') *c -= 32;
    if (!got_base) {
        id->verdict = cnt && info[0].kind == 1 ? FC27_ID_MISMATCH : FC27_ID_ERROR;
        msg(id, cnt && info[0].kind == 1 ? "O arquivo escolhido como jogo-base é um update. Escolha o NSP do jogo-base no primeiro campo."
                                         : "Nenhum jogo-base no arquivo escolhido.");
        return 0;
    }
    if (update) {
        NxImportInfo u[16]; int uc = 0;
        if (nximport_probe(update, u, 16, &uc)) { id->verdict = FC27_ID_ERROR; msg(id, "Update ilegível: %s", nximport_last_error()); return fc27_fail("%s", id->message); }
        int found = 0;
        for (int i = 0; i < uc && !found; i++) if (u[i].kind == 1) {
            found = 1; id->has_update = 1; snprintf(id->update_tid, sizeof id->update_tid, "%s", u[i].title_id); id->update_version = u[i].version; id->content_size += u[i].size;
            char app[17]; snprintf(app, sizeof app, "%s", u[i].app_id); for (char *c = app; *c; c++) if (*c >= 'a' && *c <= 'f') *c -= 32;
            if (strcmp(app, id->base_tid)) { id->verdict = FC27_ID_MISMATCH; msg(id, "O update escolhido é do título %s, não do jogo-base %s.", app, id->base_tid); }
        }
        if (!found) { id->verdict = FC27_ID_MISMATCH; msg(id, uc && u[0].kind == 0 ? "O arquivo escolhido como update é um jogo-base." : "Nenhum update no arquivo escolhido."); return 0; }
        if (id->verdict == FC27_ID_MISMATCH) return 0;
    }
    for (char *c = id->update_tid; *c; c++) if (*c >= 'a' && *c <= 'f') *c -= 32;
    if (!strncmp(id->base_tid, "04", 2) || strcmp(id->base_tid, "0100C49025D3E000")) { fc27_classify(id); return 0; }

    // ExeFS (main, sdk, main.npdm) para uma pasta temporária: dezenas de MB, não o RomFS
    char ex[1024]; snprintf(ex, sizeof ex, "%s/exefs-ident", work);
    rm_tree(ex);
    const char *in[2] = { base, update };
    if (nximport_extract_exefs(ex, in, update ? 2 : 1, id->base_tid, NULL, NULL)) {
        id->verdict = FC27_ID_ERROR; msg(id, "ExeFS não extraído: %s", nximport_last_error());
        rm_tree(ex);
        return fc27_fail("%s", id->message);
    }
    char exefs[1024];
    if (find_exefs(ex, 3, exefs, sizeof exefs)) { id->verdict = FC27_ID_ERROR; msg(id, "O ExeFS extraído não tem main."); rm_tree(ex); return fc27_fail("%s", id->message); }
    static const char *const mods[2] = { "main", "sdk" };
    char *outs[2] = { id->main_build, id->sdk_build };
    for (int i = 0; i < 2; i++) {
        char p[1100]; snprintf(p, sizeof p, "%s/%s", exefs, mods[i]);
        uint8_t *b = NULL; size_t n = 0; Fc27Nso h;
        if (!read_file(p, &b, &n, 0x100) && !fc27_nso_parse_header_only(b, n, &h)) snprintf(outs[i], 33, "%s", h.build_hex);
        else if (i == 0) msg(id, "main ilegível (%s).", fc27_last_error());
        free(b);
    }
    { char p[1100]; snprintf(p, sizeof p, "%s/main.npdm", exefs); uint8_t *b = NULL; size_t n = 0; Fc27Npdm d;
      if (!read_file(p, &b, &n, 0x4000) && !fc27_npdm_parse(b, n, &d)) { snprintf(id->npdm_name, sizeof id->npdm_name, "%s", d.name); snprintf(id->npdm_program, sizeof id->npdm_program, "%016llX", (unsigned long long)d.program_id); }
      free(b); }
    rm_tree(ex);

    char spec[2200]; snprintf(spec, sizeof spec, update ? "nsp:%s|%s" : "nsp:%s", base, update ? update : "");
    romfs_scan(id, spec);
    fc27_classify(id);
    if (!id->nro_found && id->verdict <= FC27_ID_BASE_ONLY) msg(id, "Aviso: %s não foi encontrado no RomFS; o Peanuts carrega o renderizador desse NRO.", FC27_NRO_NAME);
    return 0;
}

int fc27_ident_tsv(const Fc27Ident *id, char *out, size_t cap) {
    int n = snprintf(out, cap,
        "verdict\t%d\nplatform\t%s\nname\t%s\nbase_tid\t%s\nbase_version\t%u\nhas_update\t%d\nupdate_tid\t%s\nupdate_version\t%u\ndisplay\t%s\n"
        "main_build\t%s\nsdk_build\t%s\nnpdm_name\t%s\nnpdm_program\t%s\nnro_found\t%d\nnro_build\t%s\nnro_size\t%llu\nnrr_count\t%d\nfps_lock\t%d\n"
        "content_size\t%llu\nprofile_source\t%s\nmessage\t%s\n",
        id->verdict, id->platform, id->name, id->base_tid, id->base_version, id->has_update, id->update_tid, id->update_version, id->display,
        id->main_build, id->sdk_build, id->npdm_name, id->npdm_program, id->nro_found, id->nro_build, (unsigned long long)id->nro_size, id->nrr_count,
        id->fps_lock, (unsigned long long)id->content_size, fc27_profile_source(), id->message);
    if (n < 0 || (size_t)n >= cap) return fc27_fail("ident.tsv: buffer pequeno");
    for (char *c = out; *c; c++) if (*c == '\r') *c = ' ';
    return n;
}

int fc27_ident_read_tsv(const char *path, Fc27Ident *id) {
    memset(id, 0, sizeof *id);
    FILE *f = fopen(path, "r");
    if (!f) return fc27_fail("%s: %s", path, strerror(errno));
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        char *tab = strchr(line, '\t'); if (!tab) continue;
        *tab = 0; char *v = tab + 1; v[strcspn(v, "\n")] = 0;
#define S(k) else if (!strcmp(line, #k)) snprintf(id->k, sizeof id->k, "%s", v)
#define U(k) else if (!strcmp(line, #k)) id->k = (__typeof__(id->k))strtoull(v, NULL, 10)
        if (0) {}
        U(verdict); S(platform); S(name); S(base_tid); U(base_version); U(has_update); S(update_tid); U(update_version); S(display);
        S(main_build); S(sdk_build); S(npdm_name); S(npdm_program); U(nro_found); S(nro_build); U(nro_size); U(nrr_count); U(fps_lock);
        U(content_size); S(message);
#undef S
#undef U
    }
    fclose(f);
    return 0;
}
