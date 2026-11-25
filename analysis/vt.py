"""Dump a C++ vtable (array of code pointers) from the unpacked image.

    python vt.py <rva> [slots]        rva may be hex (62870 / 0x62870)

Prints slot index, byte offset, target RVA and the recovered function name / module.
Stops at the first slot that is not a pointer into the image.
"""
import bisect
import sys

from pe_image import Image

img = Image()
starts = []
info = {}
for line in open('functions.tsv', encoding='utf-8'):
    p = line.rstrip('\n').split('\t')
    rva = int(p[0], 16)
    starts.append(rva)
    info[rva] = (p[2] if len(p) > 2 and p[2] != '-' else 'sub_%05X' % rva, p[1] if len(p) > 1 else '')
starts.sort()


def name(rva):
    if rva in info:
        return info[rva][0], info[rva][1]
    i = bisect.bisect_right(starts, rva) - 1
    if i >= 0:
        s = starts[i]
        return 'sub_%05X+0x%x' % (s, rva - s), info[s][1]
    return 'sub_%05X' % rva, ''


def main():
    rva = int(sys.argv[1], 16)
    slots = int(sys.argv[2]) if len(sys.argv) > 2 else 24
    print('vtable @ RVA 0x%05X' % rva)
    for s in range(slots):
        v = img.u64(rva + 8 * s)
        if not (img.base <= v < img.base + img.size):
            print('  slot %2d (+0x%03X): not a code pointer (%016X) - end' % (s, 8 * s, v))
            break
        n, m = name(v - img.base)
        print('  slot %2d (+0x%03X): %s   [%s]' % (s, 8 * s, n, m))


if __name__ == '__main__':
    main()
