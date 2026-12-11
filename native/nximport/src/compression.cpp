// NCA compression layer (bktr.h): a section's data as ranges, each plain, zeros or one LZ4 block. Recent games (and
// their updates) store the ExeFS and the RomFS this way; the hash layer below covers the stored (compressed) bytes, so
// reading the data without this layer passes every hash check and still gives the wrong bytes.
#include "bktr.h"

#include <algorithm>
#include <cstring>
#include <mutex>

namespace nx {

enum : uint64_t { MAX_LZ4_BLOCK = 64ull << 20 };
enum : uint8_t { CMP_NONE = 0, CMP_ZEROS = 1, CMP_LZ4 = 3 };

static const uint8_t *compression_info(const Section &s) { return s.header.data() + 0x178; }

bool has_compression(const Section &s) {
    const uint8_t *ci = compression_info(s);
    return le64(ci + 8) != 0;
}

bool has_sparse(const Section &s) {
    const uint8_t *si = s.header.data() + 0x148;  // sparse info: table offset, size, bucket header, physical offset, generation
    return !memcmp(si + 0x10, "BKTR", 4) && le32(si + 0x18) != 0;
}

// An LZ4 block (no frame): sequences of literals then a match; the last one literals only. The size it gives back, or
// -1 when the block is malformed or doesn't fit.
static long lz4_block(const uint8_t *src, size_t slen, uint8_t *dst, size_t dlen) {
    size_t ip = 0, op = 0;
    while (ip < slen) {
        uint8_t token = src[ip++];
        size_t lit = token >> 4;
        if (lit == 15) {
            uint8_t b;
            do {
                if (ip >= slen) return -1;
                b = src[ip++];
                lit += b;
            } while (b == 255);
        }
        if (lit > slen - ip || lit > dlen - op) return -1;
        memcpy(dst + op, src + ip, lit);
        ip += lit, op += lit;
        if (ip == slen) break;
        if (slen - ip < 2) return -1;
        size_t off = size_t(src[ip]) | size_t(src[ip + 1]) << 8;
        ip += 2;
        if (!off || off > op) return -1;
        size_t len = (token & 15) + 4;
        if ((token & 15) == 15) {
            uint8_t b;
            do {
                if (ip >= slen) return -1;
                b = src[ip++];
                len += b;
            } while (b == 255);
        }
        if (len > dlen - op) return -1;
        for (size_t i = 0; i < len; i++, op++) dst[op] = dst[op - off];  // (overlapping: byte by byte)
    }
    return long(op);
}

namespace {

class CompressedReader : public Reader {
public:
    CompressedReader(ReaderPtr data, std::vector<CompressionEntry> e, uint64_t size, std::string what)
        : Reader(std::move(what)), data_(std::move(data)), e_(std::move(e)), size_(size) {}
    uint64_t size() const override { return size_; }

protected:
    void read_impl(void *dst, uint64_t n, uint64_t off) const override {
        auto *out = static_cast<uint8_t *>(dst);
        while (n) {
            size_t i = size_t(std::upper_bound(e_.begin(), e_.end(), off,
                                               [](uint64_t o, const CompressionEntry &e) { return o < e.virt; }) - e_.begin()) - 1;
            const CompressionEntry &e = e_[i];
            uint64_t end = end_of(i), in = off - e.virt, k = std::min(n, end - off);
            if (e.type == CMP_NONE) {
                data_->read(out, k, e.phys + in);
            } else if (e.type == CMP_ZEROS) {
                memset(out, 0, size_t(k));
            } else {
                std::lock_guard<std::mutex> g(lock_);
                if (cached_ != i) decode(i);
                memcpy(out, cache_.data() + in, size_t(k));
            }
            out += k, off += k, n -= k;
        }
    }

private:
    uint64_t end_of(size_t i) const { return i + 1 < e_.size() ? e_[i + 1].virt : size_; }

    // (with lock_ held)
    void decode(size_t i) const {
        const CompressionEntry &e = e_[i];
        uint64_t vs = end_of(i) - e.virt;
        in_.resize(e.psize);
        data_->read(in_.data(), e.psize, e.phys);
        cache_.resize(size_t(vs));
        cached_ = SIZE_MAX;
        long got = lz4_block(in_.data(), in_.size(), cache_.data(), cache_.size());
        if (got != long(vs))
            fail(what() + ": the LZ4 block at " + std::to_string(e.phys) + " doesn't decompress (" + std::to_string(got) + " of " +
                     std::to_string(vs) + " bytes)",
                 what() + ": o bloco LZ4 em " + std::to_string(e.phys) + " não descomprime (" + std::to_string(got) + " de " +
                     std::to_string(vs) + " bytes)");
        cached_ = i;
    }

    ReaderPtr data_;
    std::vector<CompressionEntry> e_;
    uint64_t size_;
    mutable std::mutex lock_;
    mutable size_t cached_ = SIZE_MAX;
    mutable std::vector<uint8_t> in_, cache_;
};

}  // namespace

ReaderPtr open_compressed(ReaderPtr data, const Section &s) {
    if (!has_compression(s)) return data;
    const uint8_t *ci = compression_info(s);
    const std::string w = data->what() + " (compression)";
    uint64_t toff = le64(ci), tsize = le64(ci + 8);
    check_range(toff, tsize, data->size(), (w + " table").c_str());
    uint64_t total;
    auto e = read_compression_tree(SubReader(data, toff, tsize, w), ci + 0x10, &total);
    for (size_t i = 0; i < e.size(); i++) {
        const CompressionEntry &x = e[i];
        uint64_t vs = (i + 1 < e.size() ? e[i + 1].virt : total) - x.virt;
        bool bad;
        // (a plain range's physical size isn't used: only where it starts; every stored byte lies before the table)
        if (x.type == CMP_NONE) bad = x.phys > toff || vs > toff - x.phys;
        else if (x.type == CMP_ZEROS) bad = false;
        else if (x.type == CMP_LZ4) bad = vs > MAX_LZ4_BLOCK || x.psize == 0 || x.phys > toff || x.psize > toff - x.phys ||
                                          x.psize > vs + vs / 255 + 16;
        else
            fail(w + ": compression type " + std::to_string(x.type) + " is not supported",
                 w + ": o tipo de compressão " + std::to_string(x.type) + " não é suportado");
        if (bad) corrupt(w + " (entry " + std::to_string(i) + ")");
    }
    std::string what = data->what();
    return std::make_shared<CompressedReader>(std::move(data), std::move(e), total, std::move(what));
}

}  // namespace nx
