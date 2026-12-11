// nximport: the player's own NSP/XCI (+ update NSP) and keys into the game's files (exefs/ + romfs/, as hactool
// extracts them), or read in place (read_romfs, romfs_image) without extracting.
//
// Vindo do BOTW do Amaral (rickamaral94/Botwnspxci @ 1b5a894, tools/nximport, MIT © Peiikai). Mudanças no FC 27 Amaral:
// o Title ID deixou de ser fixo (ImportInput.title_id; o do update é title_id | 0x800), a imagem RomFS crua ficou
// acessível (romfs_image, para o fsp-srv do runtime) e o importador de DLC específico de Zelda saiu.
//
// The game is found through the packages' content metadata: the base's Application CNMT of title_id and, with an
// update, its Patch CNMT; their Program NCAs by content id. Which game version that is stays the caller's decision.
#pragma once
#include "container.h"
#include "keys.h"
#include "romfs.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nx {

constexpr uint64_t BOTW_TITLE_ID = 0x01007EF00011E000ull;  // (os testes herdados do BOTW)
constexpr uint64_t BOTW_PATCH_ID = 0x01007EF00011E800ull;
constexpr uint64_t kFc27TitleId = 0x0100C49025D3E000ull;
constexpr uint64_t kFc27PatchId = 0x0100C49025D3E800ull;
inline uint64_t patch_id_of(uint64_t title) { return title | 0x800; }

// What RomfsFeed (and the extraction) reads: a RomFS's files, each read checked against its hash tree
class RomfsSource {
public:
    virtual ~RomfsSource() = default;
    virtual const RomfsListing &romfs() const = 0;
    virtual void read_romfs(size_t file, void *dst, uint64_t n, uint64_t off) const = 0;
};

struct ImportInput {
    ReaderPtr base;  // .nsp or .xci
    PackageKind base_kind = PackageKind::NSP;
    ReaderPtr update;  // the update .nsp, or null
    ReaderPtr prod_keys;
    ReaderPtr title_keys;  // or null
    uint64_t title_id = BOTW_TITLE_ID;  // the application's; its update is patch_id_of(title_id)
    std::string game_name = "Breath of the Wild";  // for messages
};

using Progress = std::function<void(uint64_t done, uint64_t total)>;

// O que um pacote contém, pelos CNMTs (sem escolher nada): para classificar jogo errado, update trocado, Switch 2 (FC 27 Amaral)
struct ContentInfo {
    uint8_t meta_type;      // 0x80 application, 0x81 patch, 0x82 add-on
    uint64_t title_id;
    uint64_t application_id;
    uint32_t version;
};
std::vector<ContentInfo> probe_contents(const ImportInput &in, bool update_package);

class Importer : public RomfsSource {
public:
    explicit Importer(const ImportInput &in);
    ~Importer();

    uint32_t base_version() const;    // the base's CNMT version (0 for 1.0.0)
    uint32_t update_version() const;  // the update's, 0 without one
    bool has_update() const;

    // exefs/: main, main.npdm, rtld, sdk, subsdk* (the update's when there is one: it replaces the base's)
    const std::vector<Entry> &exefs() const;
    // romfs/: the RomFS (the update applied over the base's), every read checked against its hash tree
    const RomfsListing &romfs() const override;
    void read_romfs(size_t file, void *dst, uint64_t n, uint64_t off) const override;
    // The first bytes of romfs/System/Version.txt ("" without one), as the app's romfs check takes them
    std::string version_txt() const;
    // The RomFS image itself (header, tables, data; the update applied), as the game's IStorage reads it; every read
    // is checked against its hash tree
    const Reader &romfs_image() const;
    uint64_t title_id() const;
    uint64_t total_bytes() const;  // exefs + romfs file data

    // Writes dir/exefs and dir/romfs (dir made, must not hold them yet). progress (may be null) now and then;
    // cancel (may be null) checked between blocks: throws Cancelled.
    void extract_to(const std::string &dir, const Progress &progress, const std::atomic<bool> *cancel) const;

    // SHA-256 of each NCA used against its CNMT record (a whole extra read of the packages; optional)
    void verify_ncas(const Progress &progress, const std::atomic<bool> *cancel) const;

    // The Program NCAs used, by their file names in the packages ("" for the update without one): verify.sh hands
    // the same NCAs to hactool
    std::string base_program() const;
    std::string update_program() const;

    // What was opened, for logs (titles, versions, NCA names; never keys)
    std::vector<std::string> describe() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace nx
