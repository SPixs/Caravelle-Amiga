"""Vectors for test_ecfast.c, and a PC run against a BearSSL 0.6 host build.

    python3 test_ecfast.py VECTORS [--per N] [--bearssl DIR]

Writes about 16 * N records per curve and hash (P-256 and P-384; SHA-1, SHA-224, SHA-256, SHA-384, SHA-512) plus
edge cases: valid signatures and their high-s twins; a flipped bit in the hash, in r, in s or in the DER bytes;
another key; a key off the curve; r or s equal to 0, n, n + 1 or larger; malformed DER; a public key with the
wrong prefix or length; signatures whose R = u1 G + u2 Q is the point at infinity or needs a doubling. With
--bearssl (a directory where BearSSL was built with make), also compiles test_ecfast.c with ecfast.c for the PC
and runs it. Needs the cryptography package. Keys and messages are throwaway; nothing here is secret.
"""
import argparse
import hashlib
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, padding, rsa, utils

HERE = Path(__file__).resolve().parent
P256N = 0xFFFFFFFF00000000FFFFFFFFFFFFFFFFBCE6FAADA7179E84F3B9CAC2FC632551
P384N = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFC7634D81F4372DDF581A0DB248B0A77AECEC196ACCC52973
P256P = 0xFFFFFFFF00000001000000000000000000000000FFFFFFFFFFFFFFFFFFFFFFFF
P384P = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEFFFFFFFF0000000000000000FFFFFFFF
CURVES = {23: (ec.SECP256R1(), P256N, P256P, 32), 24: (ec.SECP384R1(), P384N, P384P, 48)}
HASHES = [hashes.SHA1(), hashes.SHA224(), hashes.SHA256(), hashes.SHA384(), hashes.SHA512()]
UNKNOWN = 2                       # only the agreement of the two verifiers is checked


def record(curve, expected, h, q, sig):
    return bytes([curve, expected, len(h)]) + h + bytes([len(q)]) + q + struct.pack(">H", len(sig)) + sig


def point(key):
    return key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)


def vectors(per, rnd):
    out = []
    der = utils.encode_dss_signature
    for cid, (cv, n, p, size) in CURVES.items():
        for halg in HASHES:
            for _ in range(per):
                key = ec.generate_private_key(cv)
                q = point(key)
                h = hashlib.new(halg.name, rnd.randbytes(rnd.randrange(1, 200))).digest()
                sig = key.sign(h, ec.ECDSA(utils.Prehashed(halg)))
                r, s = utils.decode_dss_signature(sig)
                bit = lambda: 1 << rnd.randrange(n.bit_length() - 1)
                out.append(record(cid, 1, h, q, sig))
                out.append(record(cid, 1, h, q, der(r, n - s)))                 # high s: also valid
                hb = bytearray(h)                                                # in the bytes that count:
                hb[rnd.randrange(min(len(hb), size))] ^= 1 << rnd.randrange(8)   # a hash is cut to the size of n
                out.append(record(cid, 0, bytes(hb), q, sig))
                out.append(record(cid, 0, h, q, der(r ^ bit(), s)))
                out.append(record(cid, 0, h, q, der(r, s ^ bit())))
                sb = bytearray(sig)
                sb[rnd.randrange(len(sb))] ^= 1 << rnd.randrange(8)
                out.append(record(cid, UNKNOWN, h, q, bytes(sb)))
                out.append(record(cid, 0, h, point(ec.generate_private_key(cv)), sig))
                qb = bytearray(q)
                qb[-1] ^= 1                                                      # y + or - 1: off the curve
                out.append(record(cid, 0, h, bytes(qb), sig))
        # Edge cases on one key.
        key = ec.generate_private_key(cv)
        q = point(key)
        h = hashlib.sha256(b"edge").digest()
        r, s = utils.decode_dss_signature(key.sign(h, ec.ECDSA(utils.Prehashed(hashes.SHA256()))))
        for rr, ss in ((0, s), (r, 0), (0, 0), (n, s), (r, n), (n + 1, s), (r, n + 1), (n - 1, s), (r, n - 1),
                       (1 << (8 * size), s), (r, 1 << (8 * size + 8)), (r + n, s), (r, s + n)):
            out.append(record(cid, 0, h, q, der(rr, ss)))
        good = der(r, s)
        out.append(record(cid, 1, h, q, good))
        for bad in (b"", good[:-1], good[:5], good + b"\x00", b"\x30\x00", b"\x31" + good[1:], b"\x30\x81" + good[1:]):
            out.append(record(cid, UNKNOWN, h, q, bad))
        for kq in (b"\x05" + q[1:], b"\x02" + q[1:1 + size], q[:-1], q + b"\x00",
                   b"\x04" + p.to_bytes(size, "big") + q[1 + size:], bytes(len(q))):
            out.append(record(cid, 0, h, kq, good))
        # Key 1 (Q = G): R = (u1 + u2) G is infinity when e + r = n, and a doubling when e = r.
        g = point(ec.derive_private_key(1, cv))
        for _ in range(20):
            r, s = rnd.randrange(1, n), rnd.randrange(1, n)
            out.append(record(cid, 0, (n - r).to_bytes(size, "big"), g, der(r, s)))
            out.append(record(cid, UNKNOWN, r.to_bytes(size, "big"), g, der(r, s)))
    return out


def rsa_vectors(count, rnd):
    """For test_sigmemo.c: valid signatures, and a bit changed in the signature, the modulus or the hash."""
    keys = [rsa.generate_private_key(public_exponent=65537, key_size=s) for s in (2048, 2048, 2048, 3072, 4096)]
    out = []
    while len(out) < count:
        key = keys[rnd.randrange(len(keys)) if len(out) % 5 == 0 else rnd.randrange(3)]
        halg = rnd.choice((hashes.SHA1(), hashes.SHA256(), hashes.SHA384(), hashes.SHA512()))
        h = rnd.randbytes(halg.digest_size)
        sig = key.sign(h, padding.PKCS1v15(), utils.Prehashed(halg))
        size = key.key_size // 8
        n, e = key.public_key().public_numbers().n.to_bytes(size, "big"), b"\x01\x00\x01"

        def put(expected, n, sig, h):
            out.append(bytes([len(h), expected]) + b"".join(struct.pack(">H", len(p)) + p for p in (n, e, sig, h)))

        def flip(data, first=0):
            b = bytearray(data)
            b[rnd.randrange(first, len(b))] ^= 1 << rnd.randrange(8)
            return bytes(b)
        put(1, n, sig, h)
        put(0, n, flip(sig, 1), h)
        put(0, flip(n[:-1], 1) + n[-1:], sig, h)
        put(0, n, sig, flip(h))
    return out


def main():
    a = argparse.ArgumentParser()
    a.add_argument("vectors", type=Path)
    a.add_argument("--per", type=int, default=150)
    a.add_argument("--bearssl", type=Path)
    o = a.parse_args()
    out = vectors(o.per, random.Random())
    o.vectors.write_bytes(b"".join(out))
    print(f"{len(out)} vectors in {o.vectors}")
    if o.bearssl:
        with tempfile.TemporaryDirectory() as d:
            exe = Path(d) / "test_ecfast"
            subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(o.bearssl / "inc"),
                            "-o", str(exe), str(HERE / "test_ecfast.c"), str(HERE / "ecfast.c"),
                            str(o.bearssl / "build" / "libbearssl.a")], check=True)
            code = subprocess.run([str(exe), str(o.vectors)]).returncode
            memo, more = Path(d) / "test_sigmemo", Path(d) / "rsa"
            more.write_bytes(b"".join(rsa_vectors(max(400, len(out)), random.Random())))
            subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-DSIGMEMO_HOST", "-I",
                            str(o.bearssl / "inc"), "-o", str(memo), str(HERE / "test_sigmemo.c"), str(HERE / "sigmemo.c"),
                            str(HERE / "ecfast.c"), str(HERE / "fastrsa.c"), str(o.bearssl / "build" / "libbearssl.a")], check=True)
            sys.exit(code or subprocess.run([str(memo), str(o.vectors), str(more)]).returncode)


if __name__ == "__main__":
    main()
