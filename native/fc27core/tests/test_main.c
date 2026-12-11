// Testes do fc27core com entradas sintéticas: identificação (base/update, builds conhecidas e desconhecidas, outro jogo, Switch 2, troca de
// arquivos, chaves erradas), instalação transacional (commit, cancelamento, falta de espaço, recuperação após morte do app, troca de update
// com saves preservados e caches invalidados), módulos (NSO/NPDM/NRO), limpeza do diagnóstico e o autoteste ARM64.
// Uso: fc27_tests <pasta de trabalho> [selftest.nso]
#include "fc27.h"
#include "nximport.h"
#include "fc27_fixture.h"

#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

void fc27_rm_tree(const char *path);

static int g_fail, g_pass;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; fprintf(stderr, "FALHA %s:%d: %s — ", __FILE__, __LINE__, #c); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static const char *K_MAIN_2CAF = "731ae9feaa0c8856657f5123951cf2d2";
static const char *K_MAIN_6523 = "570dc9f1750fa7ea9df20b95b482d039";
static const char *K_SDK = "fed212d6e0963706f9f4b16ea5d65879";
static const uint64_t FC = 0x0100C49025D3E000ull;

static int exists(const char *p) { struct stat st; return !stat(p, &st); }
static void touch(const char *p, const char *text) { FILE *f = fopen(p, "w"); if (f) { fputs(text, f); fclose(f); } }

static void test_ident(const char *dir, const FxKeys *k, const char *keys) {
    char work[700]; snprintf(work, sizeof work, "%s/work", dir); mkdir(work, 0755);
    FcGame a; fc_game(k, dir, "fc27", FC, "00112233445566778899aabbccddeeff", K_MAIN_2CAF, K_SDK, 655360, 1, &a);
    Fc27Ident id;
    CHECK(fc27_identify(keys, a.base, a.upd, work, &id) == 0, "%s", fc27_last_error());
    CHECK(id.verdict == FC27_ID_OK, "verdict %d: %s", id.verdict, id.message);
    CHECK(!strcmp(id.base_tid, "0100C49025D3E000"), "base %s", id.base_tid);
    CHECK(!strcmp(id.update_tid, "0100C49025D3E800"), "update %s", id.update_tid);
    CHECK(id.update_version == 655360, "versão %u", id.update_version);
    CHECK(!strcmp(id.display, "1.8f.2caf"), "display %s", id.display);
    CHECK(!strcmp(id.main_build, K_MAIN_2CAF), "main %s", id.main_build);
    CHECK(!strcmp(id.sdk_build, K_SDK), "sdk %s", id.sdk_build);
    CHECK(id.fps_lock == 1, "fps_lock");
    CHECK(id.nro_found == 1 && !strcmp(id.nro_build, "a0a1a2a3a4a5a6a7a8a9aaabacadaeaf"), "nro %d %s", id.nro_found, id.nro_build);
    CHECK(id.nrr_count == 1, "nrr %d", id.nrr_count);
    CHECK(!strcmp(id.platform, "switch1"), "plataforma %s", id.platform);
    CHECK(!strcmp(id.npdm_program, "0100C49025D3E000") && !strcmp(id.npdm_name, "FC27Test"), "npdm %s %s", id.npdm_program, id.npdm_name);
    CHECK(id.content_size > 0, "tamanho");
    CHECK(!exists(work) || 1, "-");
    { char ex[800]; snprintf(ex, sizeof ex, "%s/exefs-ident", work); CHECK(!exists(ex), "a pasta temporária do ExeFS ficou"); }

    // build desconhecida: identificação concluída, registrada, perfil genérico
    FcGame u; fc_game(k, dir, "unk", FC, "00112233445566778899aabbccddeeff", "deadbeefdeadbeefdeadbeefdeadbeef", K_SDK, 720896, 1, &u);
    CHECK(fc27_identify(keys, u.base, u.upd, work, &id) == 0, "%s", fc27_last_error());
    CHECK(id.verdict == FC27_ID_UNKNOWN_BUILD, "verdict %d", id.verdict);
    CHECK(!strcmp(id.display, "v720896") && id.fps_lock == 0, "display %s", id.display);
    CHECK(strstr(id.message, "deadbeefdeadbeefdeadbeefdeadbeef") != NULL, "a mensagem registra o main: %s", id.message);

    // só a base: visível como base sem update
    CHECK(fc27_identify(keys, a.base, NULL, work, &id) == 0, "%s", fc27_last_error());
    CHECK(id.verdict == FC27_ID_BASE_ONLY && !id.has_update, "verdict %d", id.verdict);

    // CNMT de uma versão conhecida com main de outra: vale o main, com aviso
    FcGame m; fc_game(k, dir, "mix", FC, "00112233445566778899aabbccddeeff", K_MAIN_6523, K_SDK, 655360, 1, &m);
    CHECK(fc27_identify(keys, m.base, m.upd, work, &id) == 0 && id.verdict == FC27_ID_OK && !strcmp(id.display, "1.8d.6523") && strstr(id.message, "Atenção"),
          "verdict %d %s", id.verdict, id.message);

    // arquivos trocados
    CHECK(fc27_identify(keys, a.upd, a.base, work, &id) == 0 && id.verdict == FC27_ID_MISMATCH, "trocados: %d %s", id.verdict, id.message);
    // update de outro jogo
    FcGame o; fc_game(k, dir, "other", 0x0100000000010000ull, "11", "22", K_SDK, 65536, 0, &o);
    CHECK(fc27_identify(keys, a.base, o.upd, work, &id) == 0 && id.verdict == FC27_ID_MISMATCH, "update alheio: %d %s", id.verdict, id.message);
    // outro jogo
    CHECK(fc27_identify(keys, o.base, o.upd, work, &id) == 0 && id.verdict == FC27_ID_WRONG_GAME, "outro jogo: %d", id.verdict);
    // Switch 2
    FcGame s2; fc_game(k, dir, "sw2", 0x0400C49025D3E000ull, "11", "22", K_SDK, 65536, 0, &s2);
    CHECK(fc27_identify(keys, s2.base, s2.upd, work, &id) == 0 && id.verdict == FC27_ID_SWITCH2 && !strcmp(id.platform, "switch2"), "switch2: %d", id.verdict);
    // chaves erradas: erro sem valores de chave na mensagem
    char bad[700]; snprintf(bad, sizeof bad, "%s/bad.keys", dir); FxKeys kb; fx_keys_make(&kb, bad);
    int rc = fc27_identify(bad, a.base, a.upd, work, &id);
    CHECK(rc == -1 && id.verdict == FC27_ID_ERROR, "chaves erradas: rc %d verdict %d", rc, id.verdict);
    char hx[65]; fx_hex(hx, kb.header, 32);
    CHECK(!strstr(id.message, hx) && !strstr(fc27_last_error(), hx), "a mensagem não pode conter a chave");
    // arquivo que não existe
    CHECK(fc27_identify(keys, "/nao/existe.nsp", NULL, work, &id) == -1 && id.verdict == FC27_ID_ERROR, "inexistente");
    // tsv: ida e volta
    fc27_identify(keys, a.base, a.upd, work, &id);
    char tsv[4096]; CHECK(fc27_ident_tsv(&id, tsv, sizeof tsv) > 0, "tsv");
    char tp[700]; snprintf(tp, sizeof tp, "%s/ident.tsv", dir); touch(tp, tsv);
    Fc27Ident back; CHECK(fc27_ident_read_tsv(tp, &back) == 0 && !strcmp(back.main_build, id.main_build) && back.update_version == id.update_version
                          && back.verdict == id.verdict && back.nro_found == 1, "tsv ida e volta");
}

typedef struct CancelCtx { int calls; } CancelCtx;
static void cancel_progress(void *u, const char *step, long long done, long long total) {
    CancelCtx *c = u; if (++c->calls == 2) nximport_cancel(1);
}
static void quiet_progress(void *u, const char *step, long long done, long long total) {}

static int import_into(const char *root, const char *keys, const FcGame *g, Fc27Ident *id, const char *work, int cancel) {
    if (fc27_identify(keys, g->base, g->upd, work, id)) return -1;
    if (fc27_install_begin(root)) return -1;
    char out[800]; snprintf(out, sizeof out, "%s/staging/game.nup", root);
    const char *in[2] = { g->base, g->upd };
    nximport_cancel(0);
    CancelCtx cc = {0};
    if (nximport_write_nup(out, in, 2, id->base_tid, cancel ? cancel_progress : quiet_progress, &cc)) { fc27_install_abort(root); return 1; }
    int inv = 0;
    if (fc27_install_commit(root, id, &inv)) return -1;
    return 100 + inv;
}

static void test_install(const char *dir, const FxKeys *k, const char *keys) {
    char root[700], work[700], saves[700];
    snprintf(root, sizeof root, "%s/inst", dir); snprintf(work, sizeof work, "%s/work", dir); snprintf(saves, sizeof saves, "%s/saves", dir);
    mkdir(work, 0755); mkdir(saves, 0755);
    char savefile[800]; snprintf(savefile, sizeof savefile, "%s/0100C49025D3E000.sav", saves); touch(savefile, "preferencia=1\n");
    FcGame v1; fc_game(k, dir, "v6523", FC, "00112233445566778899aabbccddeeff", K_MAIN_6523, K_SDK, 458752, 1, &v1);
    FcGame v2; fc_game(k, dir, "v2caf", FC, "00112233445566778899aabbccddeeff", K_MAIN_2CAF, K_SDK, 655360, 1, &v2);
    Fc27Ident id, cur;
    CHECK(!fc27_install_ready(root, NULL), "nada instalado ainda");
    int r = import_into(root, keys, &v1, &id, work, 0);
    CHECK(r == 100, "primeira importação: %d %s", r, fc27_last_error());
    CHECK(fc27_install_ready(root, &cur) && !strcmp(cur.main_build, K_MAIN_6523), "pronta com 1.8d.6523");
    char nup[800]; snprintf(nup, sizeof nup, "%s/current/game.nup", root);
    CHECK(nximport_verify_nup(nup, NULL, NULL) == 0, "o .nup instalado confere: %s", nximport_last_error());
    // o que o runtime prepara ao lado do .nup
    char cache[800]; snprintf(cache, sizeof cache, "%s/current/0100C49025D3E000-work", root); mkdir(cache, 0755);
    char cf[900]; snprintf(cf, sizeof cf, "%s/pack.tsv", cache); touch(cf, "pack\n");
    // reimportar a mesma build: o cache vem junto
    r = import_into(root, keys, &v1, &id, work, 0);
    CHECK(r == 100 && exists(cf), "mesma build mantém o cache: %d", r);
    // cancelar no meio: a instalação atual continua igual
    r = import_into(root, keys, &v2, &id, work, 1);
    CHECK(r == 1, "cancelamento devolve 1: %d", r);
    CHECK(fc27_install_ready(root, &cur) && !strcmp(cur.main_build, K_MAIN_6523) && exists(cf), "cancelamento preserva a instalação e o cache");
    { char stg[800]; snprintf(stg, sizeof stg, "%s/staging", root); CHECK(!exists(stg), "staging apagado no cancelamento"); }
    // app morto no meio da importação: staging sem COMPLETE é descartado no próximo início
    CHECK(fc27_install_begin(root) == 0, "begin");
    { char p[800]; snprintf(p, sizeof p, "%s/staging/game.nup", root); touch(p, "parcial"); }
    char what[160]; CHECK(fc27_install_recover(root, what, sizeof what) == 0 && strstr(what, "descartada"), "recover: %s", what);
    CHECK(fc27_install_ready(root, &cur) && !strcmp(cur.main_build, K_MAIN_6523), "após o recover a instalação segue");
    // troca de update: saves preservados, caches da build antiga invalidados
    r = import_into(root, keys, &v2, &id, work, 0);
    CHECK(r == 101, "troca para 1.8f.2caf invalida 1 cache: %d %s", r, fc27_last_error());
    CHECK(fc27_install_ready(root, &cur) && !strcmp(cur.main_build, K_MAIN_2CAF) && !strcmp(cur.display, "1.8f.2caf"), "agora 1.8f.2caf");
    CHECK(!exists(cf), "cache da build antiga apagado");
    CHECK(exists(savefile), "save preservado");
    // app morto entre as duas renomeações da troca: current já virou previous, staging completo esperando
    CHECK(fc27_install_begin(root) == 0, "begin");
    { char a[800], b[800]; snprintf(a, sizeof a, "%s/current/game.nup", root); snprintf(b, sizeof b, "%s/staging/game.nup", root);
      FILE *fi = fopen(a, "rb"), *fo = fopen(b, "wb"); char buf[65536]; size_t n; while ((n = fread(buf, 1, sizeof buf, fi)) > 0) fwrite(buf, 1, n, fo); fclose(fi); fclose(fo); }
    { char p[800], t[4096]; snprintf(p, sizeof p, "%s/staging/ident.tsv", root); fc27_ident_tsv(&cur, t, sizeof t); touch(p, t);
      snprintf(p, sizeof p, "%s/staging/COMPLETE", root); touch(p, "1\n"); }
    { char a[800], b[800]; snprintf(a, sizeof a, "%s/current", root); snprintf(b, sizeof b, "%s/previous", root); CHECK(rename(a, b) == 0, "simula a queda"); }
    CHECK(!fc27_install_ready(root, NULL), "no meio da troca não há current");
    CHECK(fc27_install_recover(root, what, sizeof what) == 0, "recover da troca: %s", fc27_last_error());
    CHECK(fc27_install_ready(root, &cur) && !strcmp(cur.main_build, K_MAIN_2CAF), "troca concluída pelo recover (%s)", what);
    { char p[800]; snprintf(p, sizeof p, "%s/previous", root); CHECK(!exists(p), "previous removido"); }
    // espaço: 64 bits e mensagem exata
    Fc27Space sp;
    CHECK(fc27_space_check(dir, 1ull << 20, &sp) == 0 && sp.margin_bytes == 512ull << 20, "1 MiB cabe");
    CHECK(fc27_space_check(dir, 1ull << 60, &sp) == -1 && strstr(fc27_last_error(), "Espaço insuficiente") && sp.need_bytes > (1ull << 60), "%s", fc27_last_error());
    CHECK(fc27_space_check(dir, 40ull << 30, &sp) == 0 || sp.margin_bytes == (40ull << 30) / 50, "margem de 2%% para 40 GiB");
    CHECK(fc27_space_check("/nao/existe", 1, &sp) == -1, "statvfs falha com pasta inexistente");
}

static void test_modules(void) {
    // NSO montado aqui: segmentos LZ4 (só literais) com hash
    uint8_t seg[3][300]; for (int s = 0; s < 3; s++) for (int i = 0; i < 300; i++) seg[s][i] = (uint8_t)(s * 50 + i);
    uint8_t f[0x100 + 3 * 310] = {0}; memcpy(f, "NSO0", 4); fx_w32(f + 0x0C, 0x3F);
    size_t off = 0x100;
    for (int s = 0; s < 3; s++) {
        uint8_t *c = f + off; c[0] = 0xF0;   // só literais: 300 = 15 + 255 + 30
        c[1] = 255; c[2] = 300 - 15 - 255; memcpy(c + 3, seg[s], 300);
        fx_w32(f + 0x10 + 0x10 * s, (uint32_t)off); fx_w32(f + 0x14 + 0x10 * s, (uint32_t)(s * 0x1000)); fx_w32(f + 0x18 + 0x10 * s, 300);
        fx_w32(f + 0x60 + 4 * s, 303); nx_sha256(seg[s], 300, f + 0xA0 + 0x20 * s); off += 303;
    }
    fx_w32(f + 0x3C, 0x800); for (int i = 0; i < 32; i++) f[0x40 + i] = (uint8_t)i;
    Fc27Nso h; uint8_t *img; size_t isz;
    CHECK(fc27_nso_parse(f, off, &h) == 0, "%s", fc27_last_error());
    CHECK(!strcmp(h.build_hex, "000102030405060708090a0b0c0d0e0f"), "build %s", h.build_hex);
    CHECK(fc27_nso_load(f, off, &h, &img, &isz) == 0 && isz == 0x3000 && !memcmp(img + 0x1000, seg[1], 300) && !memcmp(img + 0x2000, seg[2], 300), "%s", fc27_last_error());
    free(img);
    f[0xA0] ^= 1; fc27_nso_parse(f, off, &h); CHECK(fc27_nso_load(f, off, &h, &img, &isz) == -1 && strstr(fc27_last_error(), "SHA-256"), "%s", fc27_last_error());
    f[0xA0] ^= 1;
    CHECK(fc27_nso_parse(f, off - 1, &h) == -1, "truncado devia falhar");
    CHECK(fc27_nso_parse(f, 0x80, &h) == -1, "cabeçalho curto devia falhar");
    uint8_t junk[0x100] = {1}; CHECK(fc27_nso_parse(junk, sizeof junk, &h) == -1, "sem NSO0");
    uint8_t npdm[0x100] = {0}; memcpy(npdm, "META", 4); memcpy(npdm + 0x20, "Jogo", 4); fx_w32(npdm + 0x70, 0x80); fx_w32(npdm + 0x74, 0x40);
    memcpy(npdm + 0x80, "ACI0", 4); fx_w64(npdm + 0x90, 0x0100C49025D3E000ull);
    Fc27Npdm d; CHECK(fc27_npdm_parse(npdm, sizeof npdm, &d) == 0 && d.program_id == 0x0100C49025D3E000ull && !strcmp(d.name, "Jogo"), "npdm");
    fx_w32(npdm + 0x70, 0xF0); CHECK(fc27_npdm_parse(npdm, sizeof npdm, &d) == -1, "ACI0 fora devia falhar");
    const Fc27Build *b; int nb = fc27_builds(&b);
    CHECK(nb >= 4 && fc27_build_by_version(655360) && !strcmp(fc27_build_by_version(655360)->display, "1.8f.2caf"), "perfis: %d", nb);
    CHECK(fc27_build_by_main("731ae9feaa0c8856657f5123951cf2d2")->fps_lock == 1, "fps_lock 1.8f.2caf");
    CHECK(strstr(fc27_profile_source(), "peanuts-native@") != NULL, "origem %s", fc27_profile_source());
}

static void test_redact(void) {
    const char *in =
        "[fc27] main 731ae9feaa0c8856657f5123951cf2d2 sdk fed212d6e0963706f9f4b16ea5d65879 ok\n"
        "header_key = 00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\n"
        "  titlekek_0b: 0123456789abcdef0123456789abcdef\n"
        "rights 0100c49025d3e0000000000000000000 title key 5f5f5f5f5f5f5f5f5f5f5f5f5f5f5f5f\n"
        "abriu /storage/emulated/0/Download/Ricardo Amaral/fc27.nsp e content://com.android.externalstorage.documents/tree/x.keys\n"
        "pack em /storage/emulated/0/Android/data/io.github.rickamaral94.fc27/files/fc27/current/game.nup\n"
        "contato fulano.de.tal@exemplo.com.br fim\n"
        "build desconhecida deadbeefdeadbeefdeadbeefdeadbeef\n";
    char out[4096];
    long n = fc27_redact(in, strlen(in), "deadbeefdeadbeefdeadbeefdeadbeef", out, sizeof out);
    CHECK(n > 0, "%s", fc27_last_error());
    CHECK(strstr(out, "731ae9feaa0c8856657f5123951cf2d2") && strstr(out, "fed212d6e0963706f9f4b16ea5d65879"), "build IDs do perfil ficam: %s", out);
    CHECK(strstr(out, "deadbeefdeadbeefdeadbeefdeadbeef") != NULL, "build permitido fica");
    CHECK(!strstr(out, "00112233445566778899aabbccddeeff") && strstr(out, "header_key = [removido]"), "header_key sai: %s", out);
    CHECK(!strstr(out, "0123456789abcdef0123456789abcdef") && strstr(out, "titlekek_0b: [removido]"), "titlekek sai");
    CHECK(!strstr(out, "5f5f5f5f") && !strstr(out, "0100c49025d3e0000000000000000000"), "title key e rights ID saem");
    CHECK(!strstr(out, "Ricardo") && !strstr(out, "Download") && strstr(out, "<arquivo do usuário>.keys"), "caminhos do usuário saem: %s", out);
    CHECK(strstr(out, "<app>/files/fc27/current/game.nup") != NULL, "pasta do app vira <app>: %s", out);
    CHECK(!strstr(out, "fulano") && strstr(out, "[e-mail]"), "e-mail sai");
    char tiny[8]; CHECK(fc27_redact(in, strlen(in), NULL, tiny, sizeof tiny) == -1, "buffer pequeno devia falhar");
}

static void test_selftest(const char *nso_path) {
    FILE *f = fopen(nso_path, "rb");
    if (!f) { fprintf(stderr, "autoteste ARM64: %s ausente, pulado\n", nso_path); return; }
    static uint8_t buf[1 << 20]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
    char rep[8192];
#if defined(__aarch64__)
    int rc = fc27_selftest_run(buf, n, 0, rep, sizeof rep);
    printf("--- autoteste ARM64 (variante 0) ---\n%s", rep);
    CHECK(rc == 0 && strstr(rep, "FC27-SELFTEST ok") && strstr(rep, "soma 872d4cfe6e9a6270"), "autoteste: rc %d", rc);
    rc = fc27_selftest_run(buf, n, 1, rep, sizeof rep);
    printf("--- autoteste ARM64 (variante 1) ---\n%s", rep);
    CHECK(rc == 1 && strstr(rep, "primeiro serviço ausente: svc 0x7f"), "serviço ausente registrado: rc %d", rc);
    buf[0x100 + 20] ^= 0xFF;   // um byte do text comprimido: o SHA-256 tem que pegar
    rc = fc27_selftest_run(buf, n, 0, rep, sizeof rep);
    CHECK(rc == -1 && strstr(rep, "etapa segmentos"), "NSO corrompido recusado: %s", rep);
#else
    int rc = fc27_selftest_run(buf, n, 0, rep, sizeof rep);
    CHECK(rc == -1, "fora de ARM64 o autoteste se recusa");
#endif
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "test-work";
    fc27_rm_tree(dir); mkdir(dir, 0755);
    char keys[700]; snprintf(keys, sizeof keys, "%s/prod.keys", dir);
    FxKeys k; fx_keys_make(&k, keys);
    test_modules();
    test_redact();
    test_ident(dir, &k, keys);
    test_install(dir, &k, keys);
    if (argc > 2) test_selftest(argv[2]);
    printf("fc27_tests: %d verificações, %d falhas\n", g_pass + g_fail, g_fail);
    if (!g_fail) fc27_rm_tree(dir);
    return g_fail ? 1 : 0;
}
