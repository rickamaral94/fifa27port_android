// NCA compression layer (bktr.h, compression.cpp): sections stored as plain, zeros and LZ4 ranges above the hash layer,
// as recent games and their updates have them. The hashes cover the stored bytes, so only the right bytes out of the
// importer show the layer was applied.
#include "bktr.h"
#include "nximport.h"
#include "synth.h"
#include "test.h"

#include <cstring>

using namespace nx;

std::string temp_dir();
void rm_tree(const std::string &p);
synth::Bytes read_file(const std::string &p);

namespace {

ReaderPtr mem(const synth::Bytes &b, const char *what) { return std::make_shared<MemReader>(b, what); }

// Code-like bytes: repeats at many distances, runs of zeros, some noise
synth::Bytes compressible(std::mt19937_64 &rng, size_t n) {
    synth::Bytes b;
    synth::Bytes words = synth::random_bytes(rng, 512);
    while (b.size() < n) {
        uint64_t r = rng() % 10;
        if (r < 6) {
            size_t at = rng() % 400, len = 4 + rng() % 100;
            b.insert(b.end(), words.begin() + at, words.begin() + at + len);
        } else if (r < 8) {
            b.insert(b.end(), size_t(rng() % 5000), 0);
        } else {
            auto x = synth::random_bytes(rng, 1 + rng() % 64);
            b.insert(b.end(), x.begin(), x.end());
        }
    }
    b.resize(n);
    return b;
}

synth::Files exefs_of(std::mt19937_64 &rng) {
    synth::Files f = synth::sample_exefs(rng);
    f[0].second = compressible(rng, 300000);  // main
    memcpy(f[0].second.data(), "NSO0", 4);
    f.push_back({"subsdk9", synth::Bytes(70000, 0)});
    return f;
}

ImportInput input(const synth::Keys &keys, const synth::Files &base, const synth::Files *update) {
    ImportInput in;
    in.base = mem(synth::pfs0(base), "base.nsp");
    if (update) in.update = mem(synth::pfs0(*update), "update.nsp");
    std::string k = keys.prod_keys();
    in.prod_keys = mem(synth::Bytes(k.begin(), k.end()), "prod.keys");
    return in;
}

void check_out(const Importer &imp, const synth::Files &exefs, const synth::Files &romfs) {
    std::string dir = temp_dir(), out = dir + "/o";
    imp.extract_to(out, nullptr, nullptr);
    for (auto &f : exefs) CHECK(read_file(out + "/exefs/" + f.first) == f.second);
    for (auto &f : romfs) CHECK(read_file(out + "/romfs/" + f.first) == f.second);
    rm_tree(dir);
}

}  // namespace

TEST(lz4_block_roundtrip) {
    // the generator against the layer's decoder, through a one-range section: sizes around the format's edges
    std::mt19937_64 rng(5);
    for (size_t n : {size_t(0), size_t(1), size_t(11), size_t(12), size_t(13), size_t(4096), size_t(70000)}) {
        synth::Bytes d = compressible(rng, n);
        synth::Bytes z = synth::lz4_compress(d);
        CHECK(z.size() <= n + n / 255 + 16);
        uint8_t info[0x28];
        synth::Bytes stored = synth::compression_layer(d, info, n ? n : 1);
        Section s{};
        s.header.fill(0);
        memcpy(s.header.data() + 0x178, info, 0x28);
        if (!n) continue;  // (no entries: nothing to read)
        CHECK(has_compression(s));
        auto r = open_compressed(mem(stored, "data"), s);
        CHECK(r->size() == n);
        CHECK(r->read_vec(n, 0) == d);
    }
}

TEST(compressed_base_game) {
    std::mt19937_64 rng(77);
    synth::Keys keys(rng);
    synth::GameSpec s;
    s.exefs = exefs_of(rng);
    s.romfs = synth::sample_romfs(rng);
    s.romfs.push_back({"Data/zeros.bin", synth::Bytes(40000, 0)});
    s.romfs.push_back({"Data/code.bin", compressible(rng, 120000)});
    s.compress = true;
    auto g = synth::game(keys, s, rng);
    Importer imp(input(keys, g.package, nullptr));
    REQUIRE(imp.exefs().size() == s.exefs.size());
    check_out(imp, s.exefs, s.romfs);
    // reads at odd offsets and across ranges
    for (auto &e : imp.exefs())
        if (e.name == "main") {
            CHECK(e.data->read_vec(10000, 4093) == synth::Bytes(s.exefs[0].second.begin() + 4093, s.exefs[0].second.begin() + 14093));
            CHECK(e.data->read_vec(1, 299999)[0] == s.exefs[0].second[299999]);
        }
}

TEST(compressed_update) {
    std::mt19937_64 rng(78);
    synth::Keys keys(rng);
    synth::GameSpec b;
    b.exefs = exefs_of(rng);
    b.romfs = synth::sample_romfs(rng);
    b.romfs.push_back({"Data/code.bin", compressible(rng, 90000)});
    b.compress = true;
    auto base = synth::game(keys, b, rng);
    synth::GameSpec u;
    u.title_id = BOTW_PATCH_ID;
    u.meta_type = 0x81;
    u.version = 262144;
    u.exefs = exefs_of(rng);
    u.romfs = b.romfs;
    u.romfs[0].second = {'2', '.', '0', '.', '0'};
    for (size_t i = 500; i < 3000; i++) u.romfs.back().second[i] ^= 0x33;
    u.base_romfs = &b.romfs;
    u.compress = true;
    auto upd = synth::game(keys, u, rng);
    Importer imp(input(keys, base.package, &upd.package));
    CHECK(imp.has_update());
    CHECK(imp.version_txt() == "2.0.0");
    check_out(imp, u.exefs, u.romfs);
}
