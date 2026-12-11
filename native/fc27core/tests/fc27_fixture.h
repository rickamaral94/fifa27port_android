// Pacotes sintéticos com a forma do FC 27: base + update (BKTR) gerados com o fixture público do libnximport do Peanuts Native
// (dm/peanuts/import/tests/nsp_fixture.h: formatos públicos, chaves aleatórias do teste, nada de um console ou jogo real).
// O que muda em relação ao fx_game de lá: os build IDs de main e sdk são escolhidos pelo teste, o main.npdm é válido (META/ACI0),
// a versão do update é escolhida e o RomFS leva o Engine.Render.Core2.PlatformNvn.nro (com cabeçalho NRO0) e um .nrr.
#ifndef FC27_FIXTURE_H
#define FC27_FIXTURE_H
#include "nsp_fixture.h"

static void fc_hexbin(uint8_t *out, const char *hex) {   // 32 dígitos → 16 bytes (o resto do build ID fica zero)
    memset(out, 0, 32);
    for (int i = 0; i < 16 && hex[2 * i]; i++) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); out[i] = (uint8_t)v; }
}

static void fc_exefs(FxSec *S, const char *main_hex, const char *sdk_hex, uint64_t program_id) {
    uint8_t *hash = fx_bytes(0x200), main_nso[0x100] = {0}, sdk_nso[0x100] = {0}, npdm[0x200] = {0}; FxEnt e[3];
    memcpy(main_nso, "NSO0", 4); fc_hexbin(main_nso + 0x40, main_hex);
    memcpy(sdk_nso, "NSO0", 4); fc_hexbin(sdk_nso + 0x40, sdk_hex);
    memcpy(npdm, "META", 4); memcpy(npdm + 0x20, "FC27Test", 8); fx_w32(npdm + 0x1C, 0x100000);
    fx_w32(npdm + 0x70, 0x80); fx_w32(npdm + 0x74, 0x40); memcpy(npdm + 0x80, "ACI0", 4); fx_w64(npdm + 0x90, program_id);
    strcpy(e[0].name, "main"); e[0].p = main_nso; e[0].n = sizeof main_nso;
    strcpy(e[1].name, "main.npdm"); e[1].p = npdm; e[1].n = sizeof npdm;
    strcpy(e[2].name, "sdk"); e[2].p = sdk_nso; e[2].n = sizeof sdk_nso;
    memset(S, 0, sizeof *S); S->present = 1; S->fs_type = NX_FS_PFS0; S->crypt = 3; S->data_off = 0x200;
    fx_put(&S->body, hash, 0x200); free(hash); fx_fs0(e, 3, 0, &S->body); fx_hash_sec(S);
}

typedef struct FcGame { char base[600], upd[600]; } FcGame;

// Base (versão 0, main base_main) e update (versão upd_version, main upd_main). tid: title ID da base; o update é tid + 0x800.
static void fc_game(const FxKeys *k, const char *dir, const char *tag, uint64_t tid, const char *base_main, const char *upd_main,
                    const char *sdk, uint32_t upd_version, int with_nro, FcGame *g) {
    enum { NB = 24 };
    memset(g, 0, sizeof *g);
    snprintf(g->base, sizeof g->base, "%s/%s-base.nsp", dir, tag); snprintf(g->upd, sizeof g->upd, "%s/%s-update.nsp", dir, tag);
    FxFile *bf = calloc(NB + 2, sizeof *bf); int nbf = 0;
    for (int i = 0; i < NB; i++) {
        FxFile *f = &bf[nbf++]; fx_name(f->path, sizeof f->path, i, "b"); f->size = fx_sizes[i % 20]; f->base = -1; f->data = fx_bytes((size_t)f->size);
    }
    static uint8_t nro[0x400]; memset(nro, 0x5A, sizeof nro); memcpy(nro + 0x10, "NRO0", 4); fx_w32(nro + 0x18, sizeof nro);
    for (int i = 0; i < 16; i++) nro[0x40 + i] = (uint8_t)(0xA0 + i);
    if (with_nro) {
        FxFile *f = &bf[nbf++]; snprintf(f->path, sizeof f->path, "Engine.Render.Core2.PlatformNvn.nro"); f->size = sizeof nro; f->base = -1; f->data = nro;
        f = &bf[nbf++]; snprintf(f->path, sizeof f->path, ".nrr/fc27.nrr"); f->size = 0x100; f->base = -1; f->data = fx_bytes(0x100);
    }
    FxBuf bimg = {0}; fx_romfs(bf, nbf, &bimg);
    FxNca bn; memset(&bn, 0, sizeof bn); FxSec *S = &bn.sec[1];
    fc_exefs(&bn.sec[0], base_main, sdk, tid);
    S->present = 1; S->fs_type = NX_FS_ROMFS; S->crypt = 3; S->data_off = FX_HASH;
    { uint8_t *hash = fx_bytes(FX_HASH); fx_put(&S->body, hash, FX_HASH); free(hash); }
    fx_put(&S->body, bimg.p, bimg.n); fx_hash_sec(S);
    fx_title(k, g->base, tid, tid, 0, 0, &bn, 0, 0, 0);
    // update: metade dos arquivos igual (trechos da base via BKTR), metade nova
    FxFile *uf = calloc(nbf + 4, sizeof *uf); int nuf = 0; FxSeg *seg = calloc(nbf + 4, sizeof *seg); int ns = 0;
    for (int i = 0; i < nbf; i++) {
        FxFile *f = &uf[nuf++]; *f = bf[i];
        if (i % 2 && i < NB) { f->size = fx_sizes[(i + 3) % 20]; f->data = fx_bytes((size_t)f->size); f->base = -1; }
        else f->base = (int64_t)(FX_HASH + bf[i].at);
    }
    FxBuf uimg = {0}; fx_romfs(uf, nuf, &uimg);
    for (int i = 0; i < nuf; i++) if (uf[i].base >= 0 && uf[i].size) { seg[ns].v = uf[i].at; seg[ns].len = uf[i].size; seg[ns++].b = (uint64_t)uf[i].base; }
    FxNca un; memset(&un, 0, sizeof un); FxBuf virt = {0}; S = &un.sec[1];
    fc_exefs(&un.sec[0], upd_main, sdk, tid);
    S->present = 1; S->fs_type = NX_FS_ROMFS; S->crypt = 4; S->data_off = FX_HASH;
    { uint8_t *hash = fx_bytes(FX_HASH); fx_put(&virt, hash, FX_HASH); free(hash); }
    fx_put(&virt, uimg.p, uimg.n); for (int i = 0; i < ns; i++) seg[i].v += FX_HASH;
    fx_layers(&virt, NX_FS_ROMFS, FX_HASH, S->hinfo); S->hinfo_set = 1; fx_patch(&virt, seg, ns, S);
    fx_title(k, g->upd, tid + 0x800, tid, 1, upd_version, &un, 0, 0, 0);
    free(virt.p); free(seg); free(uimg.p); free(bimg.p); free(uf);
    free(bn.sec[0].body.p); free(bn.sec[1].body.p); free(un.sec[0].body.p); free(un.sec[1].body.p);
}
#endif
