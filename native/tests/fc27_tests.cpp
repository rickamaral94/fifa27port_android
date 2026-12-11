// Testes do fc27core com pacotes sintéticos (chaves aleatórias geradas aqui: nenhum arquivo da Nintendo nem do jogo).
//   fc27_tests [filtro]                          roda os testes
//   fc27_tests --make-package <main.nso> <pasta> gera prod.keys, base.nsp e update.nsp de um "FC 27" sintético com <main.nso> como main
//                                                (o teste de ponta a ponta do runtime: prepare → run)
#include "fc27.h"
#include "fx.h"
#include "synth.h"
#include "test.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <ftw.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

std::vector<TestCase> &test_registry() { static std::vector<TestCase> r; return r; }
int g_failures;

using synth::Bytes;

namespace {

int rm_entry(const char *p, const struct stat *, int, struct FTW *) { return remove(p); }
void rm_tree(const std::string &p) { nftw(p.c_str(), rm_entry, 16, FTW_DEPTH | FTW_PHYS); }
std::string temp_dir() {
    const char *t = getenv("TMPDIR");
    std::string tmpl = std::string(t && *t ? t : "/tmp") + "/fc27t-XXXXXX";
    std::vector<char> b(tmpl.begin(), tmpl.end()); b.push_back(0);
    return mkdtemp(b.data()) ? std::string(b.data()) : std::string();
}
bool exists(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0; }
void write(const std::string &p, const Bytes &b) { std::ofstream f(p, std::ios::binary); f.write((const char *)b.data(), (std::streamsize)b.size()); }
void write(const std::string &p, const std::string &s) { std::ofstream f(p, std::ios::binary); f << s; }
Bytes read(const std::string &p) { std::ifstream f(p, std::ios::binary); return Bytes(std::istreambuf_iterator<char>(f), {}); }
void put32(Bytes &b, size_t o, uint32_t v) { memcpy(&b[o], &v, 4); }
void put64(Bytes &b, size_t o, uint64_t v) { memcpy(&b[o], &v, 8); }
uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

// Um NSO com segmentos text/ro/data em páginas próprias (LZ4 + SHA-256), como elf2nso.py faz
Bytes make_nso(const std::vector<uint32_t> &text_words, const uint8_t build[16], uint32_t bss = 0x1000) {
    Bytes seg[3];
    seg[0].resize(text_words.size() * 4); memcpy(seg[0].data(), text_words.data(), seg[0].size());
    seg[1] = Bytes(0x40, 0x11); seg[2] = Bytes(0x80, 0x22);
    uint32_t mem[3] = { 0, (uint32_t)((seg[0].size() + 0xFFF) & ~0xFFFu), 0 };
    mem[2] = mem[1] + 0x1000;
    Bytes h(0x100, 0);
    memcpy(&h[0], "NSO0", 4);
    put32(h, 0x0C, 0x3F);
    const char name[] = "main";
    uint32_t off = 0x100 + 4;
    Bytes body;
    for (int i = 0; i < 3; i++) {
        Bytes c = synth::lz4_compress(seg[i]);
        put32(h, 0x10 + 0x10 * i, off); put32(h, 0x14 + 0x10 * i, mem[i]); put32(h, 0x18 + 0x10 * i, (uint32_t)seg[i].size());
        put32(h, 0x60 + 4 * i, (uint32_t)c.size());
        fc27_sha256(seg[i].data(), seg[i].size(), &h[0xA0 + 0x20 * i]);
        body.insert(body.end(), c.begin(), c.end());
        off += (uint32_t)c.size();
    }
    put32(h, 0x1C, 0x100); put32(h, 0x2C, 4); put32(h, 0x3C, bss);
    memcpy(&h[0x40], build, 16);
    Bytes out = h;
    out.insert(out.end(), name, name + 4);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

Bytes make_npdm(const char *name, uint64_t program, uint32_t stack, uint8_t prio, uint8_t core) {
    Bytes b(0xC0, 0);
    memcpy(&b[0], "META", 4);
    b[0x0C] = 1; b[0x0E] = prio; b[0x0F] = core;
    put32(b, 0x1C, stack);
    memcpy(&b[0x20], name, strlen(name));
    put32(b, 0x70, 0x80); put32(b, 0x74, 0x40);
    memcpy(&b[0x80], "ACI0", 4);
    put64(b, 0x90, program);
    return b;
}

Bytes make_nro(const uint8_t build[16]) {
    Bytes b(0x3000, 0);
    memcpy(&b[0x10], "NRO0", 4);
    put32(b, 0x18, 0x3000);
    put32(b, 0x20, 0); put32(b, 0x24, 0x1000);
    put32(b, 0x28, 0x1000); put32(b, 0x2C, 0x1000);
    put32(b, 0x30, 0x2000); put32(b, 0x34, 0x1000);
    put32(b, 0x38, 0x1000);
    memcpy(&b[0x40], build, 16);
    for (size_t o = 0x100; o < 0x1000; o += 4) put32(b, o, 0xD503201F);   // nop
    put32(b, 0x200, 0xD4000001u | (0x27u << 5));                          // um svc para a recompilação achar
    return b;
}

const uint8_t kBuildA[16] = { 0x73, 0x1a, 0xe9, 0xfe, 0xaa, 0x0c, 0x88, 0x56, 0x65, 0x7f, 0x51, 0x23, 0x95, 0x1c, 0xf2, 0xd2 };   // 1.8f.2caf
const uint8_t kBuildX[16] = { 0xde, 0xad, 0xbe, 0xef, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };                                       // desconhecida
const uint8_t kBuildN[16] = { 0x4e, 0x52, 0x4f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };

std::vector<uint32_t> sample_text() {
    return { 0xD503201F, 0xD4000521 /* svc 0x29 */, 0xD53BD063 /* mrs x3,tpidrro */, 0xD53BD045 /* mrs x5,tpidr_el0 */,
             0xD51BD047 /* msr tpidr_el0,x7 */, 0xD53BE022 /* mrs x2,cntpct */, 0xD53B4200 /* mrs x0,nzcv: outro */, 0xD65F03C0 };
}

struct Pkg {
    std::mt19937_64 rng{27};
    synth::Keys keys{rng};
    synth::Files base_exefs, base_romfs, upd_exefs, upd_romfs;
    bool compress = true;   // as the real game: ExeFS and RomFS through the NCA compression layer
    explicit Pkg(const Bytes &upd_main, const Bytes &base_main) {
        base_exefs = { { "main", base_main }, { "main.npdm", make_npdm("FC27", FC27_TITLE_ID, 0x100000, 44, 0) } };
        base_romfs = { { "Data/version.txt", { '1', '.', '0' } }, { "Data/Engine.Render.Core2.PlatformNvn.nro", make_nro(kBuildN) },
                       { "Data/.nrr/fc27.nrr", Bytes(0x100, 1) }, { "Data/big.bin", synth::random_bytes(rng, 20000) } };
        upd_exefs = { { "main", upd_main }, { "main.npdm", make_npdm("FC27", FC27_TITLE_ID, 0x40000, 44, 0) } };
        upd_romfs = base_romfs;
        upd_romfs[0].second = { '1', '.', '8' };
    }
    synth::Game game(uint64_t tid, uint8_t meta, uint32_t version, const synth::Files &exefs, const synth::Files &romfs, const synth::Files *against) {
        synth::GameSpec s;
        s.title_id = tid; s.meta_type = meta; s.version = version; s.exefs = exefs; s.romfs = romfs; s.base_romfs = against;
        s.compress = compress;
        s.ex_covers_tables = true;   // como os updates recentes (o do FC 27 do Odin)
        return synth::game(keys, s, rng);
    }
    void write_all(const std::string &dir, uint32_t upd_version = 655360, uint64_t base_tid = FC27_TITLE_ID, uint64_t upd_tid = FC27_UPDATE_TITLE_ID) {
        mkdir(dir.c_str(), 0755);
        write(dir + "/prod.keys", keys.prod_keys());
        write(dir + "/base.nsp", synth::pfs0(game(base_tid, 0x80, 0, base_exefs, base_romfs, nullptr).package));
        write(dir + "/update.nsp", synth::pfs0(game(upd_tid, 0x81, upd_version, upd_exefs, upd_romfs, &base_romfs).package));
    }
};

Fc27Inputs inputs(const std::string &d, bool update = true) {
    static std::string k, b, u;
    k = d + "/prod.keys"; b = d + "/base.nsp"; u = d + "/update.nsp";
    return Fc27Inputs{ k.c_str(), nullptr, b.c_str(), update ? u.c_str() : nullptr };
}

}  // namespace

// ---- formatos ----------------------------------------------------------------------------------------------------------------
TEST(lz4_literais_e_match) {
    const uint8_t blk[] = { 0x35, 'a', 'b', 'c', 0x03, 0x00, 0x40, 'w', 'x', 'y', 'z' };
    uint8_t out[32];
    long n = fc27_lz4_decompress(blk, sizeof blk, out, sizeof out);
    REQUIRE(n == 16);
    CHECK(!memcmp(out, "abcabcabcabcwxyz", 16));
    CHECK(fc27_lz4_decompress(blk, sizeof blk, out, 8) < 0);          // destino pequeno: erro, não estouro
    const uint8_t bad[] = { 0x15, 'a', 0x09, 0x00 };                  // offset antes do início
    CHECK(fc27_lz4_decompress(bad, sizeof bad, out, sizeof out) < 0);
    Fc27Lz4Stop at = { 0, 0, "" };
    CHECK(fc27_lz4_decompress_at(bad, sizeof bad, out, sizeof out, &at) < 0);
    CHECK(at.op == 1 && strstr(at.why, "antes do início"));
}

TEST(lz4_blocos_grandes) {
    // um bloco de vários MB como o text de um main (repetições a todas as distâncias até 65535, zeros, ruído)
    std::mt19937_64 rng(9);
    Bytes d;
    Bytes words = synth::random_bytes(rng, 70000);
    while (d.size() < (6u << 20)) {
        uint64_t r = rng() % 10;
        if (r < 6) { size_t at = rng() % 69000, len = 4 + rng() % 600; d.insert(d.end(), words.begin() + at, words.begin() + at + len); }
        else if (r < 8) d.insert(d.end(), (size_t)(rng() % 3000), 0);
        else { Bytes x = synth::random_bytes(rng, 1 + rng() % 40); d.insert(d.end(), x.begin(), x.end()); }
    }
    Bytes z = synth::lz4_compress(d);
    CHECK(z.size() < d.size() / 2);
    Bytes out(d.size());
    CHECK(fc27_lz4_decompress(z.data(), z.size(), out.data(), out.size()) == (long)d.size());
    CHECK(out == d);
    Fc27Lz4Stop at = { 0, 0, "" };
    CHECK(fc27_lz4_decompress_at(z.data(), z.size() / 2, out.data(), out.size(), &at) < 0 || at.op < d.size());
}

TEST(nso_parse_e_carga) {
    Bytes nso = make_nso(sample_text(), kBuildA);
    Fc27Nso h;
    REQUIRE(!fc27_nso_parse(nso.data(), nso.size(), &h));
    CHECK(!strcmp(h.build_hex, "731ae9feaa0c8856657f5123951cf2d2"));
    uint8_t *img; size_t n;
    REQUIRE(!fc27_module_load(nso.data(), nso.size(), &h, &img, &n));
    CHECK(get32(img + 4) == 0xD4000521);
    CHECK(img[0x1000] == 0x11 && img[0x2000] == 0x22 && img[0x2080] == 0);
    free(img);
    nso[nso.size() - 1] ^= 1;                                          // data corrompido: o SHA-256 não bate
    REQUIRE(!fc27_nso_parse(nso.data(), nso.size(), &h));
    CHECK(fc27_module_load(nso.data(), nso.size(), &h, &img, &n) != 0);    // text que não é LZ4 desde o começo (5 literais e um offset além deles): o erro diz onde, mostra o início e os outros segmentos
    Bytes bad = make_nso(sample_text(), kBuildA);
    REQUIRE(!fc27_nso_parse(bad.data(), bad.size(), &h));
    const uint8_t junk[] = { 0x50, 1, 2, 3, 4, 5, 0x40, 0x00 };
    memcpy(&bad[h.seg[0].file_off], junk, sizeof junk);
    CHECK(fc27_module_load(bad.data(), bad.size(), &h, &img, &n) != 0);
    const char *e = fc27_last_error();
    CHECK(strstr(e, "offset de match antes do início") && strstr(e, "entrada 8 de") && strstr(e, "saída 5 de"));
    CHECK(strstr(e, "início: 50 01 02 03 04 05 40 00") && strstr(e, "seg 1: descomprime") && strstr(e, "seg 2: descomprime"));
}

TEST(npdm_e_nro) {
    Bytes np = make_npdm("FC27", FC27_TITLE_ID, 0x100000, 44, 1);
    Fc27Npdm d;
    REQUIRE(!fc27_npdm_parse(np.data(), np.size(), &d));
    CHECK(!strcmp(d.name, "FC27") && d.program_id == FC27_TITLE_ID && d.main_thread_stack == 0x100000 && d.main_prio == 44 && d.main_core == 1);
    np[0x80] = 'X';
    CHECK(fc27_npdm_parse(np.data(), np.size(), &d) != 0);
    Bytes nro = make_nro(kBuildN);
    Fc27Nso m;
    REQUIRE(!fc27_nro_parse_module(nro.data(), nro.size(), &m));
    CHECK(m.is_nro && m.seg[2].mem_off == 0x2000 && m.bss_size == 0x1000);
}

TEST(builds_conhecidas) {
    const Fc27Build *b = fc27_build_by_main("731ae9feaa0c8856657f5123951cf2d2");
    REQUIRE(b);
    CHECK(b->version == 655360 && !strcmp(b->display, "1.8f.2caf"));
    CHECK(fc27_build_by_version(393216) && !fc27_build_by_version(1));
    CHECK(!fc27_build_by_main("00000000000000000000000000000000"));
}

// ---- recompilação ------------------------------------------------------------------------------------------------------------
static const FxHeader *fxh(const Bytes &fx) { return (const FxHeader *)fx.data(); }
static uint32_t fx_word(const Bytes &fx, uint64_t image_off) {   // palavra da imagem (pre + módulo + post) a partir do arquivo
    const FxHeader *h = fxh(fx);
    if (image_off < h->pre_size) return get32(&fx[h->file_pre_off + image_off]);
    if (image_off < h->pre_size + h->module_size) return get32(&fx[h->file_module_off + image_off - h->pre_size]);
    return get32(&fx[h->file_post_off + image_off - h->pre_size - h->module_size]);
}
static uint64_t b_target(uint32_t w, uint64_t at) { int64_t imm = (int64_t)((uint64_t)(w & 0x3FFFFFF) << 38) >> 36; return at + (uint64_t)imm; }

TEST(recomp_stubs_e_relatorio) {
    Bytes nso = make_nso(sample_text(), kBuildA);
    uint8_t *o; size_t on; char rep[2048];
    fc27_recomp_force_traps = 0;
    REQUIRE(!fc27_recomp_mem(nso.data(), nso.size(), "main", &o, &on, rep, sizeof rep));
    Bytes fx(o, o + on); free(o);
    const FxHeader *h = fxh(fx);
    REQUIRE(!memcmp(h->magic, FX_MAGIC, 8));
    CHECK(h->n_svc == 1 && h->n_tlsro == 1 && h->n_utls_read == 1 && h->n_utls_write == 1 && h->n_cntpct == 1 && h->n_sysreg_other == 1);
    CHECK(h->n_pre == 4 && h->n_trap == 0 && h->trap_count == 0);
    CHECK(h->svc_used[0x29 / 8] & (1 << (0x29 % 8)));
    CHECK(h->pre_size % FX_PAGE == 0 && h->module_size % FX_PAGE == 0 && h->image_size == h->pre_size + h->module_size + h->post_size);
    uint64_t mod = h->pre_size;
    CHECK(fx_word(fx, mod + 0) == 0xD503201F);
    CHECK(fx_word(fx, mod + 20) == 0xD53BE042);                       // cntpct → cntvct no lugar
    CHECK(fx_word(fx, mod + 24) == 0xD53B4200);                       // nzcv intocado
    // o svc vira B para o stub na ilha anterior: stp x16,x30 ; movz w16,#0x29 ; bl svc_entry ; ldp ; b de volta
    uint32_t w = fx_word(fx, mod + 4);
    REQUIRE((w & 0xFC000000u) == 0x14000000u);
    uint64_t st = b_target(w, mod + 4);
    REQUIRE(st >= FX_ISLAND_HDR && st < h->pre_size);
    CHECK(fx_word(fx, st) == 0xA9BF7BF0u);
    CHECK(fx_word(fx, st + 4) == (0x52800010u | (0x29u << 5)));
    uint32_t bl = fx_word(fx, st + 8);
    CHECK((bl & 0xFC000000u) == 0x94000000u && b_target(bl, st + 8) == 0);
    CHECK(fx_word(fx, st + 12) == 0xA8C17BF0u);
    uint32_t back = fx_word(fx, st + 16);
    CHECK((back & 0xFC000000u) == 0x14000000u && b_target(back, st + 16) == mod + 8);
    // cabeçalho da ilha: str x17,[sp,#-16]! ; ldr x17,lit ; br x17 ; literal zerado (o carregador preenche)
    CHECK(fx_word(fx, 0) == 0xF81F0FF1u && fx_word(fx, 8) == 0xD61F0220u && fx_word(fx, 16) == 0 && fx_word(fx, 20) == 0);
    std::string r(rep);
    CHECK(contains(r, "1 svc") && contains(r, "svcs usados: 29"));
    // determinística
    REQUIRE(!fc27_recomp_mem(nso.data(), nso.size(), "main", &o, &on, rep, sizeof rep));
    CHECK(on == fx.size() && !memcmp(o, fx.data(), on));
    free(o);
}

TEST(recomp_traps) {
    Bytes nso = make_nso(sample_text(), kBuildA);
    uint8_t *o; size_t on; char rep[2048];
    fc27_recomp_force_traps = 1;
    int rc = fc27_recomp_mem(nso.data(), nso.size(), "main", &o, &on, rep, sizeof rep);
    fc27_recomp_force_traps = 0;
    REQUIRE(!rc);
    Bytes fx(o, o + on); free(o);
    const FxHeader *h = fxh(fx);
    REQUIRE(h->trap_count == 4 && h->n_pre == 0);
    const uint32_t brk = 0xD4200000u | (FX_BRK_TRAP << 5);
    uint64_t mod = h->pre_size;
    CHECK(fx_word(fx, mod + 4) == brk && fx_word(fx, mod + 8) == brk && fx_word(fx, mod + 12) == brk && fx_word(fx, mod + 16) == brk);
    FxTrap t[4]; memcpy(t, &fx[h->trap_off], sizeof t);
    CHECK(t[0].text_off == 4 && t[0].kind == FX_SITE_SVC && t[0].imm == 0x29);
    CHECK(t[1].text_off == 8 && t[1].kind == FX_SITE_TLSRO && t[1].reg == 3);
    CHECK(t[2].kind == FX_SITE_UTLS_READ && t[2].reg == 5 && t[3].kind == FX_SITE_UTLS_WRITE && t[3].reg == 7);
}

TEST(recomp_recusa_lixo) {
    uint8_t *o; size_t on; char rep[256];
    Bytes junk(0x200, 0x41);
    CHECK(fc27_recomp_mem(junk.data(), junk.size(), "main", &o, &on, rep, sizeof rep) != 0);
}

// ---- identificação -----------------------------------------------------------------------------------------------------------
TEST(identifica_build_conhecida) {
  for (bool compress : { true, false }) {   // NCAs com e sem a camada de compressão
    std::string d = temp_dir();
    Pkg p(make_nso(sample_text(), kBuildA), make_nso(sample_text(), kBuildX));
    p.compress = compress;
    p.write_all(d);
    Fc27Inputs in = inputs(d);
    Fc27Ident id;
    REQUIRE(!fc27_identify(&in, &id));
    CHECK(id.verdict == FC27_ID_OK);
    CHECK(!strcmp(id.display, "1.8f.2caf") && id.has_update && id.update_version == 655360);
    CHECK(!strcmp(id.base_tid, "0100C49025D3E000") && !strcmp(id.platform, "switch1"));
    CHECK(id.nro_found && !strcmp(id.nro_build, "4e524f0102030405060708090a0b0c0d") && id.nrr_count == 1);
    CHECK(id.module_count == 1 && !strcmp(id.modules[0], "main") && !id.has_rtld);
    CHECK(id.main_stack == 0x40000 && id.main_prio == 44);
    char tsv[4096]; REQUIRE(fc27_ident_tsv(&id, tsv, sizeof tsv) > 0);
    write(d + "/ident.tsv", std::string(tsv));
    Fc27Ident back;
    REQUIRE(!fc27_ident_read_tsv((d + "/ident.tsv").c_str(), &back));
    CHECK(back.verdict == id.verdict && !strcmp(back.main_build, id.main_build) && back.module_count == 1 && !strcmp(back.modules[0], "main"));
    rm_tree(d);
  }
}

TEST(identifica_build_desconhecida_e_so_base) {
    std::string d = temp_dir();
    Pkg p(make_nso(sample_text(), kBuildX), make_nso(sample_text(), kBuildX));
    p.write_all(d, 720896);
    Fc27Inputs in = inputs(d);
    Fc27Ident id;
    REQUIRE(!fc27_identify(&in, &id));
    CHECK(id.verdict == FC27_ID_UNKNOWN_BUILD);
    CHECK(contains(id.message, "deadbeef"));
    Fc27Inputs only = inputs(d, false);
    REQUIRE(!fc27_identify(&only, &id));
    CHECK(id.verdict == FC27_ID_BASE_ONLY && !id.has_update);
    CHECK(contains(id.message, "update") || contains(id.message, "atualização"));
    rm_tree(d);
}

TEST(identifica_recusas) {
    std::string d = temp_dir();
    Pkg p(make_nso(sample_text(), kBuildA), make_nso(sample_text(), kBuildX));
    p.write_all(d, 655360, 0x01007EF00011E000ull, 0x01007EF00011E800ull);   // outro jogo
    Fc27Inputs in = inputs(d, false);
    Fc27Ident id;
    REQUIRE(!fc27_identify(&in, &id));
    CHECK(id.verdict == FC27_ID_WRONG_GAME);
    rm_tree(d);
    d = temp_dir();
    Pkg q(make_nso(sample_text(), kBuildA), make_nso(sample_text(), kBuildX));
    q.write_all(d, 655360, FC27_TITLE_ID, 0x01007EF00011E800ull);           // update de outro jogo
    in = inputs(d);
    REQUIRE(!fc27_identify(&in, &id));
    CHECK(id.verdict == FC27_ID_MISMATCH);
    rm_tree(d);
    d = temp_dir();
    Pkg s(make_nso(sample_text(), kBuildA), make_nso(sample_text(), kBuildX));
    s.write_all(d, 655360, 0x0400C49025D3E000ull, 0x0400C49025D3E800ull);   // Switch 2
    in = inputs(d, false);
    REQUIRE(!fc27_identify(&in, &id));
    CHECK(id.verdict == FC27_ID_SWITCH2);
    in = inputs(d); in.prod_keys = "/nao/existe/prod.keys";
    CHECK(fc27_identify(&in, &id) != 0 || id.verdict == FC27_ID_ERROR);
    rm_tree(d);
}

// ---- preparação transacional ---------------------------------------------------------------------------------------------------
static int cancel_at_recomp(void *, int stage, uint64_t, uint64_t) { return stage == 2; }

TEST(prepara_cancela_falta_espaco_e_troca_update) {
    std::string d = temp_dir(), root = d + "/inst";
    mkdir(root.c_str(), 0755);
    Pkg p(make_nso(sample_text(), kBuildA), make_nso(sample_text(), kBuildX));
    p.write_all(d);
    Fc27Inputs in = inputs(d);
    Fc27Ident id; int inval = -1;
    REQUIRE(!fc27_prepare(&in, root.c_str(), nullptr, nullptr, &id, &inval));
    CHECK(inval == 0);
    CHECK(exists(root + "/current/fx/main.fx") && exists(root + "/current/fx/" FC27_NRO_NAME ".fx"));
    CHECK(exists(root + "/current/exefs/main.npdm") && exists(root + "/current/recomp.txt") && exists(root + "/current/COMPLETE"));
    CHECK(!exists(root + "/staging"));
    Fc27Ident ready;
    CHECK(fc27_install_ready(root.c_str(), &ready) && ready.verdict == FC27_ID_OK);
    Bytes fx1 = read(root + "/current/fx/main.fx");
    mkdir((root + "/current/shader-cache").c_str(), 0755);
    write(root + "/current/shader-cache/x.bin", std::string("cache"));
    mkdir((root + "/saves").c_str(), 0755);
    write(root + "/saves/slot0.sav", std::string("save"));

    // cancelado na recompilação: a instalação atual fica
    CHECK(fc27_prepare(&in, root.c_str(), cancel_at_recomp, nullptr, &id, &inval) != 0);
    CHECK(contains(fc27_last_error(), "preservada"));
    CHECK(read(root + "/current/fx/main.fx") == fx1 && !exists(root + "/staging") && exists(root + "/current/shader-cache/x.bin"));

    // sem espaço: idem
    fc27_test_free_bytes = 1 << 20;
    int rc = fc27_prepare(&in, root.c_str(), nullptr, nullptr, &id, &inval);
    fc27_test_free_bytes = 0;
    CHECK(rc != 0 && contains(fc27_last_error(), "Espaço insuficiente"));
    CHECK(fc27_install_ready(root.c_str(), nullptr) && read(root + "/current/fx/main.fx") == fx1);

    // outro update (outra build do main): o cache da build anterior é invalidado; o save fica
    Pkg p2(make_nso(sample_text(), kBuildX), make_nso(sample_text(), kBuildX));
    p2.keys = p.keys;
    std::string d2 = d + "/u2";
    p2.write_all(d2, 720896);
    Fc27Inputs in2 = inputs(d2);
    REQUIRE(!fc27_prepare(&in2, root.c_str(), nullptr, nullptr, &id, &inval));
    CHECK(id.verdict == FC27_ID_UNKNOWN_BUILD);
    CHECK(inval >= 1 && !exists(root + "/current/shader-cache/x.bin"));
    CHECK(exists(root + "/saves/slot0.sav"));
    CHECK(read(root + "/current/fx/main.fx") != fx1);
    rm_tree(d);
}

TEST(diagnostico_sem_dados_privados) {
    const char *in = "header_key = 00112233445566778899aabbccddeeff\nabrindo /storage/emulated/0/Jogos/fc27.nsp\nbuild 731ae9fe ok\n";
    char out[512];
    long n = fc27_redact(in, strlen(in), "", out, sizeof out);
    REQUIRE(n > 0);
    std::string s(out, (size_t)n);
    CHECK(!contains(s, "00112233445566778899aabbccddeeff"));
    CHECK(!contains(s, "/storage/emulated/0/Jogos"));
    CHECK(contains(s, "build 731ae9fe ok"));
}

// ---- pacote para o teste de ponta a ponta ----------------------------------------------------------------------------------------
static int make_package(const char *nso_path, const char *dir) {
    Bytes main = read(nso_path);
    if (main.size() < 0x100) { fprintf(stderr, "%s: NSO ilegível\n", nso_path); return 1; }
    Pkg p(main, make_nso(sample_text(), kBuildX));
    p.write_all(dir, 720896);
    printf("%s: prod.keys, base.nsp, update.nsp\n", dir);
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 4 && !strcmp(argv[1], "--make-package")) return make_package(argv[2], argv[3]);
    int run = 0;
    for (auto &t : test_registry()) {
        if (argc > 1 && !strstr(t.name, argv[1])) continue;
        int before = g_failures;
        fprintf(stderr, "[ RUN  ] %s\n", t.name);
        try {
            t.fn();
        } catch (const RequireFailed &) {
        } catch (const std::exception &e) {
            fprintf(stderr, "  exceção: %s\n", e.what());
            g_failures++;
        }
        fprintf(stderr, "[ %s ] %s\n", g_failures == before ? " OK " : "FAIL", t.name);
        run++;
    }
    fprintf(stderr, "%d testes, %d falhas\n", run, g_failures);
    return g_failures ? 1 : 0;
}
