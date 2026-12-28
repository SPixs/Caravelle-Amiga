"""Write gcmfast_tables.h: the round table of AES and the reduction table of GHASH, from their definitions.

    python3 gcmfast_tables.py > gcmfast_tables.h
"""


def xtime(a):
    return a << 1 ^ (0x11B if a & 0x80 else 0)


def sbox():
    p, q, out = 1, 1, [0] * 256
    while True:
        p ^= xtime(p) & 0xFF                             # times 3
        q ^= q << 1                                      # divided by 3
        q ^= q << 2
        q = (q ^ q << 4) & 0xFF
        if q & 0x80:
            q ^= 0x09
        r = q | q << 8
        out[p] = (q ^ r >> 7 ^ r >> 6 ^ r >> 5 ^ r >> 4) & 0xFF ^ 0x63
        if p == 1:
            break
    out[0] = 0x63
    return out


def main():
    box = sbox()
    assert box[1] == 0x7C and box[0x53] == 0xED and box[255] == 0x16 and sorted(box) == list(range(256))
    rounds = [(xtime(s) & 0xFF) << 24 | s << 16 | s << 8 | (xtime(s) & 0xFF ^ s) for s in box]
    reduce = []
    for b in range(256):
        v = 0
        for k in range(8):
            if b >> k & 1:
                v ^= 0xE100 >> 7 - k
        reduce.append(v)
    print('/* Written by gcmfast_tables.py. */')
    print('/* { 2 S(x), S(x), S(x), 3 S(x) }, most significant byte first */')
    print('const uint32_t gcmfast_round[256] = {')
    for i in range(0, 256, 8):
        print('    ' + ' '.join(f'0x{v:08X},' for v in rounds[i:i + 8]))
    print('};')
    print('/* what the eight bits that leave at the end bring back in the first sixteen */')
    print('const uint16_t gcmfast_reduce[256] = {')
    for i in range(0, 256, 12):
        print('    ' + ' '.join(f'0x{v:04X},' for v in reduce[i:i + 12]))
    print('};')


main()
