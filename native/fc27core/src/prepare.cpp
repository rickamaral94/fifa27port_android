// Preparação do jogo: identificar → extrair o ExeFS e o NRO do renderizador → recompilar cada módulo (.fx) → troca transacional.
// Tudo vai para <root>/staging; só um staging completo vira current/. A RomFS fica nos NSPs: o runtime a lê no lugar.
#include "fc27.h"
#include "fc27_err.h"
#include "nximport.h"

#include <cerrno>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <vector>

void fc27_ident_fill(const nx::Importer &imp, Fc27Ident *id);   // ident.cpp

namespace {
struct Cancel {};

std::vector<uint8_t> read_all(const nx::Reader &r, Fc27Progress cb, void *ctx, uint64_t &done, uint64_t total) {
    std::vector<uint8_t> v(r.size());
    const uint64_t chunk = 4u << 20;
    for (uint64_t off = 0; off < v.size(); off += chunk) {
        uint64_t n = v.size() - off < chunk ? v.size() - off : chunk;
        r.read(v.data() + off, n, off);
        done += n;
        if (cb && cb(ctx, 1, done, total)) throw Cancel();
    }
    return v;
}
}  // namespace

extern "C" int fc27_prepare(const Fc27Inputs *in, const char *root, Fc27Progress cb, void *ctx, Fc27Ident *id, int *invalidated) {
    if (invalidated) *invalidated = 0;
    if (fc27_install_begin(root)) return -1;
    std::string stg = std::string(root) + "/staging";
    auto fail_abort = [&](const char *why) { std::string m = why; fc27_install_abort(root); return fc27_fail("%s", m.c_str()); };
    if (cb && cb(ctx, 0, 0, 1)) return fail_abort("Cancelado. A instalação atual foi preservada.");
    if (fc27_identify(in, id)) { std::string m = fc27_last_error(); return fail_abort(m.c_str()); }
    if (id->verdict >= FC27_ID_MISMATCH) return fail_abort(id->message);
    try {
        Fc27Inputs copy = *in;
        nx::ImportInput x;
        x.prod_keys = nx::open_file(copy.prod_keys);
        if (copy.title_keys && *copy.title_keys) x.title_keys = nx::open_file(copy.title_keys);
        x.base = nx::open_file(copy.base);
        x.update = copy.update && *copy.update ? nx::open_file(copy.update) : (id->has_update ? x.base : nullptr);
        x.title_id = FC27_TITLE_ID; x.game_name = "EA SPORTS FC 27";
        nx::Importer imp(x);

        // espaço: o ExeFS + o NRO, e o .fx de cada um (texto descomprimido + ilhas): ~3x os módulos
        uint64_t content = (id->exefs_bytes + id->nro_size) * 3;
        Fc27Space sp;
        if (fc27_space_check(root, content, &sp)) { std::string m = fc27_last_error(); return fail_abort(m.c_str()); }
        if (cb && cb(ctx, 0, 1, 1)) throw Cancel();

        mkdir((stg + "/exefs").c_str(), 0755);
        mkdir((stg + "/fx").c_str(), 0755);
        mkdir((stg + "/nro").c_str(), 0755);
        uint64_t total = id->exefs_bytes + id->nro_size, done = 0;
        std::string report;
        struct Mod { std::string name; std::vector<uint8_t> bytes; };
        std::vector<Mod> mods;
        for (auto &e : imp.exefs()) {
            auto v = read_all(*e.data, cb, ctx, done, total);
            if (fc27_write_file((stg + "/exefs/" + e.name).c_str(), v.data(), v.size())) throw nx::Error(fc27_last_error(), fc27_last_error());
            for (int i = 0; i < id->module_count; i++) if (e.name == id->modules[i]) { mods.push_back({e.name, std::move(v)}); break; }
        }
        if (id->nro_found) {
            auto &rf = imp.romfs();
            for (size_t i = 0; i < rf.files.size(); i++) {
                if (rf.files[i].path != id->nro_path) continue;
                std::vector<uint8_t> v(rf.files[i].size);
                const uint64_t chunk = 4u << 20;
                for (uint64_t off = 0; off < v.size(); off += chunk) {
                    uint64_t n = v.size() - off < chunk ? v.size() - off : chunk;
                    imp.read_romfs(i, v.data() + off, n, off);
                    done += n;
                    if (cb && cb(ctx, 1, done, total)) throw Cancel();
                }
                if (fc27_write_file((stg + "/nro/" FC27_NRO_NAME).c_str(), v.data(), v.size())) throw nx::Error(fc27_last_error(), fc27_last_error());
                mods.push_back({FC27_NRO_NAME, std::move(v)});
                break;
            }
        }
        // recompilação, módulo a módulo (o main do FC 27 tem ~186 MB de texto)
        uint64_t rtotal = 0, rdone = 0;
        for (auto &m : mods) rtotal += m.bytes.size();
        for (auto &m : mods) {
            char rep[2048] = "";
            std::string out = stg + "/fx/" + m.name + ".fx";
            if (fc27_recomp(m.bytes.data(), m.bytes.size(), m.name.c_str(), out.c_str(), rep, sizeof rep)) {
                std::string why = std::string("Recompilação de ") + m.name + " falhou: " + fc27_last_error();
                return fail_abort(why.c_str());
            }
            report += rep;
            rdone += m.bytes.size();
            std::vector<uint8_t>().swap(m.bytes);
            if (cb && cb(ctx, 2, rdone, rtotal)) throw Cancel();
        }
        if (fc27_write_file((stg + "/recomp.txt").c_str(), report.data(), report.size())) throw nx::Error(fc27_last_error(), fc27_last_error());
    } catch (const Cancel &) {
        return fail_abort("Cancelado. A instalação atual foi preservada.");
    } catch (const nx::Error &e) {
        std::string m = e.pt();
        return fail_abort(m.c_str());
    } catch (const std::bad_alloc &) {
        return fail_abort("Sem memória durante a preparação. A instalação atual foi preservada.");
    }
    return fc27_install_commit(root, id, invalidated);
}
