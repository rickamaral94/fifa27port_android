#!/usr/bin/env python3
"""ELF (aarch64, três PT_LOAD: R-X, R, RW) → NSO com segmentos LZ4 e SHA-256, build ID da nota GNU. Formato: switchbrew, NSO.

O LZ4 aqui é um bloco só de literais (válido para qualquer descompressor LZ4): o objetivo é exercitar o caminho de descompressão do
carregador, não comprimir. Uso: elf2nso.py <entrada.elf> <saída.nso> [nome do módulo]
"""
import hashlib
import struct
import sys


def lz4_literals(data: bytes) -> bytes:
    n = len(data)
    tok, extra = (15 << 4, bytearray()) if n >= 15 else (n << 4, bytearray())
    if n >= 15:
        rest = n - 15
        while rest >= 255:
            extra.append(255)
            rest -= 255
        extra.append(rest)
    return bytes([tok]) + bytes(extra) + data


def main():
    src, dst = sys.argv[1], sys.argv[2]
    name = (sys.argv[3] if len(sys.argv) > 3 else 'fc27selftest').encode()
    elf = open(src, 'rb').read()
    if elf[:4] != b'\x7fELF' or elf[4] != 2 or struct.unpack_from('<H', elf, 18)[0] != 183:
        sys.exit('não é um ELF64 aarch64')
    phoff, = struct.unpack_from('<Q', elf, 32)
    phentsize, phnum = struct.unpack_from('<HH', elf, 54)
    loads, build = [], b''
    for i in range(phnum):
        p_type, p_flags, p_off, p_vaddr, _, p_filesz, p_memsz, _ = struct.unpack_from('<IIQQQQQQ', elf, phoff + i * phentsize)
        if p_type == 1:
            loads.append((p_flags, p_off, p_vaddr, p_filesz, p_memsz))
        elif p_type == 4:
            note = elf[p_off:p_off + p_filesz]
            namesz, descsz, ntype = struct.unpack_from('<III', note, 0)
            if ntype == 3:
                build = note[12 + ((namesz + 3) & ~3):][:descsz]
    if len(loads) != 3 or [l[0] for l in loads] != [5, 4, 6]:
        sys.exit(f'esperava 3 PT_LOAD R-X, R, RW; vieram {[l[0] for l in loads]}')
    segs = []
    for flags, off, vaddr, filesz, memsz in loads:
        data = elf[off:off + filesz]
        segs.append((vaddr, data, memsz - filesz))
    bss = segs[2][2]
    header = bytearray(0x100)
    header[0:4] = b'NSO0'
    struct.pack_into('<I', header, 0x0C, 0b111111)   # os três segmentos comprimidos e com hash
    body = bytearray()
    off = 0x100 + len(name)
    comp = [lz4_literals(s[1]) for s in segs]
    for i, (vaddr, data, _) in enumerate(segs):
        struct.pack_into('<III', header, 0x10 + 0x10 * i, off, vaddr, len(data))
        struct.pack_into('<I', header, 0x60 + 4 * i, len(comp[i]))
        header[0xA0 + 0x20 * i:0xC0 + 0x20 * i] = hashlib.sha256(data).digest()
        body += comp[i]
        off += len(comp[i])
    struct.pack_into('<I', header, 0x1C, 0x100)          # nome do módulo logo depois do cabeçalho
    struct.pack_into('<I', header, 0x2C, len(name))
    struct.pack_into('<I', header, 0x3C, bss)
    header[0x40:0x40 + 32] = (build + bytes(32))[:32]
    open(dst, 'wb').write(bytes(header) + name + bytes(body))
    print(f'{dst}: build {build[:16].hex()}, text {len(segs[0][1])}, ro {len(segs[1][1])}, data {len(segs[2][1])}, bss {bss}')


if __name__ == '__main__':
    main()
