#!/usr/bin/env python3
"""Converts a raw hard disk image into a dynamic VHD (only used blocks are stored).

usage: raw2vhd.py disk.img disk.vhd        the source is only read
"""
import os, struct, sys, time, uuid

BLOCK = 2 * 1024 * 1024
BITMAP = 512


def checksum(data):
    return ~sum(data) & 0xFFFFFFFF


def geometry(sectors):
    sectors = min(sectors, 65535 * 16 * 255)
    if sectors >= 65535 * 16 * 63:
        spt, heads = 255, 16
        cth = sectors // spt
    else:
        spt = 17
        cth = sectors // spt
        heads = max((cth + 1023) // 1024, 4)
        if cth >= heads * 1024 or heads > 16:
            spt, heads = 31, 16
            cth = sectors // spt
        if cth >= heads * 1024:
            spt, heads = 63, 16
            cth = sectors // spt
    return cth // heads, heads, spt


def make_footer(size):
    f = bytearray(512)
    struct.pack_into('>8sIIQI4sI4sQQHBBII16s', f, 0, b'conectix', 2, 0x10000, 512,
                     int(time.time()) - 946684800, b'uae ', 0x10000, b'Mac ', size, size,
                     *geometry(size // 512), 3, 0, uuid.uuid4().bytes)
    struct.pack_into('>I', f, 64, checksum(f))
    return bytes(f)


def main(src, dst):
    if os.path.exists(dst):
        sys.exit(dst + ' already exists')
    with open(src, 'rb') as i, open(dst, 'wb') as o:
        size = os.fstat(i.fileno()).st_size
        if size % 512:
            sys.exit('image size is not a multiple of 512')
        entries = (size + BLOCK - 1) // BLOCK
        table = [0xFFFFFFFF] * entries
        table_size = (entries * 4 + 511) & ~511
        footer = make_footer(size)
        header = bytearray(1024)
        struct.pack_into('>8sQQIII', header, 0, b'cxsparse', 0xFFFFFFFFFFFFFFFF, 1536, 0x10000, entries, BLOCK)
        struct.pack_into('>I', header, 36, checksum(header))
        o.write(footer + header + b'\xff' * table_size)
        pos = 1536 + table_size
        offset = 0
        while offset < size:
            try:  # skip holes of sparse files
                data_at = os.lseek(i.fileno(), offset, os.SEEK_DATA)
            except OSError:
                break
            offset = max(offset, data_at // BLOCK * BLOCK)
            i.seek(offset)
            data = i.read(BLOCK)
            if data.strip(b'\0'):
                table[offset // BLOCK] = pos // 512
                o.write(b'\xff' * BITMAP + data.ljust(BLOCK, b'\0'))
                pos += BITMAP + BLOCK
            offset += BLOCK
        o.write(footer)
        o.seek(1536)
        o.write(struct.pack('>%dI' % entries, *table))
    print('%d of %d blocks used, %.1f MB' % (entries - table.count(0xFFFFFFFF), entries, pos / 2**20))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
