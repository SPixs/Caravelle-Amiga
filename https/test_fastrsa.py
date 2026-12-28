"""Vectors for test_fastrsa.c, and a PC run against a BearSSL 0.6 host build.

    python3 test_fastrsa.py VECTORS [--per N] [--bearssl DIR]

RSA keys of 1,024 to 4,096 bits, some of a length that is not a multiple of 32, exponents 3, 17, 65,537 and odd ones; for
each, N signatures: valid ones, then a flipped bit in the signature, the hash or the modulus, signatures that are 0, 1, the
modulus or above it, a wrong length, leading zeros, an even modulus. Expected: 1 valid, 0 not, 2 whatever BearSSL answers.
The keys are made here from random.Random(1): throwaway. No package needed.
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
PREFIX = {'sha256': bytes.fromhex('3031300d060960864801650304020105000420'), 'sha384': bytes.fromhex('3041300d060960864801650304020205000430'),
          'sha1': bytes.fromhex('3021300906052b0e03021a05000414')}


def prime(rnd, bits, e):
    while True:
        p = rnd.getrandbits(bits) | 1 | 3 << bits - 2
        if any(p % q == 0 for q in (3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47)) or (p - 1) % e == 0 and e > 1:
            continue
        if all(pow(b, p - 1, p) == 1 for b in (2, 3, 5)):
            return p


def key(rnd, bits, e):
    while True:
        p, q = prime(rnd, bits - bits // 2, e), prime(rnd, bits // 2, e)
        n = p * q
        try:
            d = pow(e, -1, (p - 1) * (q - 1))
        except ValueError:
            continue
        if n.bit_length() == bits:
            return n, d


def record(expected, name, n, e, sig, h):
    kind = list(PREFIX).index(name)
    return b''.join([bytes([expected, kind, len(h)]), h] + [struct.pack('>H', len(v)) + v for v in (n, e, sig)])


def vectors(per, rnd):
    out = []
    for bits, e in ((1024, 65537), (1024, 3), (1031, 65537), (1000, 17), (2048, 65537), (2048, 3), (2047, 65537), (2056, 0x10003), (3072, 65537),
                    (4096, 65537), (4096, 3), (2048, 0xFFFFFFFB)):
        n, d = key(rnd, bits, e)
        size = (bits + 7) // 8
        nb, eb = n.to_bytes(size, 'big'), e.to_bytes((e.bit_length() + 7) // 8, 'big')
        for k in range(per):
            name = rnd.choice(list(PREFIX))
            h = hashlib.new(name, rnd.randbytes(20)).digest()
            em = b'\0\1' + b'\xff' * (size - 3 - len(PREFIX[name]) - len(h)) + b'\0' + PREFIX[name] + h
            s = pow(int.from_bytes(em, 'big'), d, n)
            sb = s.to_bytes(size, 'big')
            flip = lambda b: (int.from_bytes(b, 'big') ^ 1 << rnd.randrange(8 * len(b) - 9)).to_bytes(len(b), 'big')
            out += [record(1, name, nb, eb, sb, h), record(0, name, nb, eb, flip(sb), h), record(0, name, nb, eb, sb, flip(h)),
                    record(1, name, b'\0\0' + nb, b'\0' + eb, sb, h), record(2, name, flip(nb), eb, sb, h)]
            if k % 4 == 0:
                out += [record(0, name, nb, eb, v.to_bytes(size, 'big'), h) for v in (0, 1, n - 1, n, min(n + 1, 256 ** size - 1), 256 ** size - 1)]
                out += [record(0, name, nb, eb, sb[1:], h), record(0, name, nb, eb, b'\0' + sb, h), record(2, name, nb, b'', sb, h), record(2, name, nb, b'\1', sb, h),
                        record(2, name, nb, b'\2', sb, h), record(2, name, nb, b'\1\0\0\0\1', sb, h), record(2, name, nb, b'\4', sb, h),
                        record(0, name, b'', eb, sb, h), record(2, name, (n - 1).to_bytes(size, 'big'), eb, sb, h), record(2, name, nb[size // 2:], eb, sb[size // 2:], h),
                        record(2, name, b'\3', eb, b'\2', h), record(2, name, b'\1', eb, b'\0', h), record(2, name, rnd.randbytes(45) + b'\1', eb, bytes(46), h)]
    return out


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('vectors', type=Path)
    a.add_argument('--per', type=int, default=8)
    a.add_argument('--bearssl', type=Path)
    o = a.parse_args()
    v = vectors(o.per, random.Random(1))
    o.vectors.write_bytes(struct.pack('>H', len(v)) + b''.join(v))
    print(len(v), 'vectors')
    if o.bearssl:
        with tempfile.TemporaryDirectory() as work:
            exe = Path(work)/'test_fastrsa'
            subprocess.run(['cc', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-I', o.bearssl/'inc', HERE/'test_fastrsa.c', HERE/'fastrsa.c',
                            o.bearssl/'build/libbearssl.a', '-o', exe], check=True)
            subprocess.run([exe, o.vectors], check=True)


if __name__ == '__main__':
    main()
