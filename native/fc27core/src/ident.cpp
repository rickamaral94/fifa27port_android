// Identificação da cópia do jogador: plataforma, título, base e update, versões, módulos do ExeFS e seus build IDs, NPDM, e na RomFS o NRO do
// renderizador (Engine.Render.Core2.PlatformNvn.nro) e os .nrr. Lê os pacotes no lugar com o nximport (nada da RomFS é copiado).
#include "fc27.h"
#include "fc27_err.h"
#include "nximport.h"

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdlib>
#include <string>
#include <vector>

static void msg(Fc27Ident *id, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void msg(Fc27Ident *id, const char *fmt, ...) {
    size_t at = strlen(id->message);
    if (at >= sizeof id->message - 1) return;
    if (at) id->message[at++] = ' ';
    va_list ap; va_start(ap, fmt); vsnprintf(id->message + at, sizeof id->message - at, fmt, ap); va_end(ap);
}
static void tidstr(char out[17], uint64_t v) { snprintf(out, 17, "%016llX", (unsigned long long)v); }

extern "C" void fc27_classify(Fc27Ident *id) {
    char want[17]; tidstr(want, FC27_TITLE_ID);
    if (id->verdict == FC27_ID_ERROR || id->verdict == FC27_ID_MISMATCH) return;
    if (!strncmp(id->base_tid, "04", 2)) {   // títulos de Switch 2 começam com 04
        snprintf(id->platform, sizeof id->platform, "switch2");
        id->verdict = FC27_ID_SWITCH2;
        msg(id, "Este pacote é de Switch 2 (title ID %s). Este app roda a edição de Switch 1 do FC 27 (%s).", id->base_tid, want);
        return;
    }
    snprintf(id->platform, sizeof id->platform, "%s", id->base_tid[0] ? "switch1" : "?");
    if (strcmp(id->base_tid, want)) {
        id->verdict = FC27_ID_WRONG_GAME;
        msg(id, "O jogo-base escolhido tem o title ID %s; o FC 27 de Switch 1 é %s.", id->base_tid[0] ? id->base_tid : "(nenhum)", want);
        return;
    }
    if (id->has_update) {
        char upd[17]; tidstr(upd, FC27_UPDATE_TITLE_ID);
        if (strcmp(id->update_tid, upd)) {
            id->verdict = FC27_ID_MISMATCH;
            msg(id, "O update escolhido (%s) não é do FC 27 (o update dele é %s).", id->update_tid, upd);
            return;
        }
    }
    const Fc27Build *b = id->main_build[0] ? fc27_build_by_main(id->main_build) : NULL;
    const Fc27Build *bv = fc27_build_by_version(id->has_update ? id->update_version : id->base_version);
    if (b) snprintf(id->display, sizeof id->display, "%s", b->display);
    else snprintf(id->display, sizeof id->display, "v%u", id->has_update ? id->update_version : id->base_version);
    if (b) {
        id->verdict = FC27_ID_OK;
        if (bv && bv != b) msg(id, "Atenção: o CNMT diz v%u (%s) mas o main é o da %s; vale o main.", id->has_update ? id->update_version : id->base_version, bv->display, b->display);
        if (id->sdk_build[0] && strcmp(id->sdk_build, b->sdk_build)) msg(id, "Atenção: o sdk (%s) difere do registrado (%s).", id->sdk_build, b->sdk_build);
        msg(id, "Build %s reconhecida (main %s).", b->display, b->main_build);
        return;
    }
    if (!id->has_update) {
        id->verdict = FC27_ID_BASE_ONLY;
        msg(id, "Só o jogo-base (v%u, main %s), sem update. As builds registradas são de updates (1.8d.6523, 1.8d.f570, 1.8f.2caf); a base é "
                "preparada do mesmo jeito e fica registrada.", id->base_version, id->main_build[0] ? id->main_build : "?");
        return;
    }
    id->verdict = FC27_ID_UNKNOWN_BUILD;
    msg(id, "Build desconhecida: update v%u, main %s, sdk %s. A identificação foi concluída e registrada; ajustes específicos de outras builds "
            "ficam desligados para ela.", id->update_version, id->main_build[0] ? id->main_build : "?", id->sdk_build[0] ? id->sdk_build : "?");
}

static nx::ImportInput make_input(const Fc27Inputs *in) {
    nx::ImportInput x;
    x.prod_keys = nx::open_file(in->prod_keys);
    if (in->title_keys && *in->title_keys) x.title_keys = nx::open_file(in->title_keys);
    x.base = nx::open_file(in->base);
    std::string b = in->base;
    if (b.size() > 4 && (b.compare(b.size() - 4, 4, ".xci") == 0 || b.compare(b.size() - 4, 4, ".XCI") == 0)) x.base_kind = nx::PackageKind::XCI;
    if (in->update && *in->update) x.update = nx::open_file(in->update);
    x.title_id = FC27_TITLE_ID;
    x.game_name = "EA SPORTS FC 27";
    return x;
}

// Ordem de carga do Horizon: rtld, main, subsdk0..9, sdk
static int load_rank(const std::string &n) {
    if (n == "rtld") return 0;
    if (n == "main") return 1;
    if (n.compare(0, 6, "subsdk") == 0) return 2 + atoi(n.c_str() + 6);
    if (n == "sdk") return 20;
    return -1;
}

// Preenche id a partir de um Importer já aberto (usado também pela preparação)
void fc27_ident_fill(const nx::Importer &imp, Fc27Ident *id) {
    std::vector<std::pair<int, const nx::Entry *>> mods;
    for (auto &e : imp.exefs()) {
        id->exefs_bytes += e.data->size();
        int r = load_rank(e.name);
        if (r >= 0) mods.push_back({r, &e});
        if (e.name == "main.npdm") {
            uint64_t n = e.data->size() < 0x8000 ? e.data->size() : 0x8000;
            auto v = e.data->read_vec(n, 0);
            Fc27Npdm d;
            if (!fc27_npdm_parse(v.data(), v.size(), &d)) {
                snprintf(id->npdm_name, sizeof id->npdm_name, "%s", d.name);
                tidstr(id->npdm_program, d.program_id);
                id->main_stack = d.main_thread_stack; id->main_prio = d.main_prio; id->main_core = d.main_core;
            } else msg(id, "main.npdm ilegível (%s).", fc27_last_error());
        }
    }
    std::sort(mods.begin(), mods.end(), [](auto &a, auto &b) { return a.first < b.first; });
    for (auto &m : mods) {
        if (id->module_count >= FC27_MAX_MODULES) break;
        int k = id->module_count++;
        snprintf(id->modules[k], sizeof id->modules[k], "%s", m.second->name.c_str());
        if (m.second->name == "rtld") id->has_rtld = 1;
        uint64_t n = m.second->data->size() < 0x100 ? m.second->data->size() : 0x100;
        auto v = m.second->data->read_vec(n, 0);
        Fc27Nso h;
        if (!fc27_nso_parse_header_only(v.data(), v.size(), &h)) {
            snprintf(id->module_builds[k], 33, "%s", h.build_hex);
            if (m.second->name == "main") snprintf(id->main_build, sizeof id->main_build, "%s", h.build_hex);
            if (m.second->name == "sdk") snprintf(id->sdk_build, sizeof id->sdk_build, "%s", h.build_hex);
        } else msg(id, "%s ilegível (%s).", m.second->name.c_str(), fc27_last_error());
    }
    auto &rf = imp.romfs();
    id->romfs_files = (int)rf.files.size();
    id->romfs_bytes = rf.total_bytes;
    std::string want = FC27_NRO_NAME;
    for (size_t i = 0; i < rf.files.size(); i++) {
        const std::string &p = rf.files[i].path;
        if (p.size() >= 4 && p.compare(p.size() - 4, 4, ".nrr") == 0) id->nrr_count++;
        bool name_match = p.size() >= want.size() && p.compare(p.size() - want.size(), want.size(), want) == 0 &&
                          (p.size() == want.size() || p[p.size() - want.size() - 1] == '/');
        if (name_match && !id->nro_found && rf.files[i].size >= 0x80) {
            uint8_t head[0x80];
            imp.read_romfs(i, head, sizeof head, 0);
            Fc27Nro nro;
            if (!fc27_nro_parse(head, sizeof head, &nro)) {
                id->nro_found = 1;
                snprintf(id->nro_build, sizeof id->nro_build, "%s", nro.build_hex);
                id->nro_size = rf.files[i].size;
                snprintf(id->nro_path, sizeof id->nro_path, "%s", p.c_str());
            } else msg(id, "%s existe na RomFS mas não tem cabeçalho NRO0.", p.c_str());
        }
    }
}

extern "C" int fc27_identify(const Fc27Inputs *in, Fc27Ident *id) {
    memset(id, 0, sizeof *id);
    snprintf(id->platform, sizeof id->platform, "?");
    try {
        nx::ImportInput x = make_input(in);
        // o que há em cada pacote
        bool got_base = false, base_has_patch = false;
        for (auto &c : nx::probe_contents(x, false)) {
            if (c.meta_type == 0x80 && !got_base) { got_base = true; tidstr(id->base_tid, c.title_id); id->base_version = c.version; }
            else if (c.meta_type == 0x81) base_has_patch = true;
        }
        if (!got_base) {
            id->verdict = base_has_patch ? FC27_ID_MISMATCH : FC27_ID_ERROR;
            msg(id, base_has_patch ? "O arquivo escolhido como jogo-base é um update. Escolha o NSP do jogo-base no primeiro campo."
                                   : "Nenhum jogo-base no arquivo escolhido.");
            return 0;
        }
        if (!x.update && base_has_patch) x.update = x.base;   // base e update no mesmo pacote
        if (x.update) {
            bool found = false, has_app = false;
            for (auto &c : nx::probe_contents(x, true)) {
                if (c.meta_type == 0x80) has_app = true;
                if (c.meta_type != 0x81 || found) continue;
                found = true; id->has_update = 1; tidstr(id->update_tid, c.title_id); id->update_version = c.version;
                char app[17]; tidstr(app, c.application_id);
                if (strcmp(app, id->base_tid)) {
                    id->verdict = FC27_ID_MISMATCH;
                    msg(id, "O update escolhido é do título %s, não do jogo-base %s.", app, id->base_tid);
                    return 0;
                }
            }
            if (!found) {
                id->verdict = FC27_ID_MISMATCH;
                msg(id, has_app ? "O arquivo escolhido como update é um jogo-base." : "Nenhum update no arquivo escolhido.");
                return 0;
            }
        }
        if (strcmp(id->base_tid, "0100C49025D3E000")) { fc27_classify(id); return 0; }
        nx::Importer imp(x);
        fc27_ident_fill(imp, id);
    } catch (const nx::Error &e) {
        id->verdict = FC27_ID_ERROR;
        msg(id, "%s", e.pt().c_str());
        return fc27_fail("%s", id->message);
    } catch (const std::exception &e) {
        id->verdict = FC27_ID_ERROR;
        msg(id, "Falha lendo os pacotes: %s", e.what());
        return fc27_fail("%s", id->message);
    }
    fc27_classify(id);
    if (id->verdict <= FC27_ID_BASE_ONLY) {
        if (!id->nro_found) msg(id, "Aviso: %s não foi encontrado na RomFS.", FC27_NRO_NAME);
        if (!id->has_rtld) msg(id, "O ExeFS não tem rtld: o runtime faz a vinculação dinâmica dos módulos ele mesmo.");
    }
    return 0;
}

extern "C" int fc27_ident_tsv(const Fc27Ident *id, char *out, size_t cap) {
    std::string mods, builds;
    for (int i = 0; i < id->module_count; i++) { mods += (i ? " " : ""); mods += id->modules[i]; builds += (i ? " " : ""); builds += id->module_builds[i]; }
    int n = snprintf(out, cap,
        "verdict\t%d\nplatform\t%s\nbase_tid\t%s\nbase_version\t%u\nhas_update\t%d\nupdate_tid\t%s\nupdate_version\t%u\ndisplay\t%s\n"
        "main_build\t%s\nsdk_build\t%s\nmodules\t%s\nmodule_builds\t%s\nhas_rtld\t%d\nnpdm_name\t%s\nnpdm_program\t%s\nmain_stack\t%u\n"
        "main_prio\t%u\nmain_core\t%u\nnro_found\t%d\nnro_build\t%s\nnro_size\t%llu\nnro_path\t%s\nnrr_count\t%d\nromfs_files\t%d\n"
        "romfs_bytes\t%llu\nexefs_bytes\t%llu\nmessage\t%s\n",
        id->verdict, id->platform, id->base_tid, id->base_version, id->has_update, id->update_tid, id->update_version, id->display,
        id->main_build, id->sdk_build, mods.c_str(), builds.c_str(), id->has_rtld, id->npdm_name, id->npdm_program, id->main_stack,
        id->main_prio, id->main_core, id->nro_found, id->nro_build, (unsigned long long)id->nro_size, id->nro_path, id->nrr_count,
        id->romfs_files, (unsigned long long)id->romfs_bytes, (unsigned long long)id->exefs_bytes, id->message);
    if (n < 0 || (size_t)n >= cap) return fc27_fail("ident.tsv: buffer pequeno");
    for (char *c = out; *c; c++) if (*c == '\r') *c = ' ';
    return n;
}

static void split_words(const char *v, char dst[][16], char bdst[][33], int *count, bool builds) {
    int k = 0;
    const char *p = v;
    while (*p && k < FC27_MAX_MODULES) {
        while (*p == ' ') p++;
        const char *e = p; while (*e && *e != ' ') e++;
        if (e == p) break;
        if (builds) snprintf(bdst[k], 33, "%.*s", (int)(e - p), p);
        else snprintf(dst[k], 16, "%.*s", (int)(e - p), p);
        k++; p = e;
    }
    if (!builds) *count = k;
}

extern "C" int fc27_ident_read_tsv(const char *path, Fc27Ident *id) {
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
        U(verdict); S(platform); S(base_tid); U(base_version); U(has_update); S(update_tid); U(update_version); S(display);
        S(main_build); S(sdk_build); U(has_rtld); S(npdm_name); S(npdm_program); U(main_stack); U(main_prio); U(main_core);
        U(nro_found); S(nro_build); U(nro_size); S(nro_path); U(nrr_count); U(romfs_files); U(romfs_bytes); U(exefs_bytes); S(message);
        else if (!strcmp(line, "modules")) split_words(v, id->modules, NULL, &id->module_count, false);
        else if (!strcmp(line, "module_builds")) split_words(v, NULL, id->module_builds, NULL, true);
#undef S
#undef U
    }
    fclose(f);
    return 0;
}
