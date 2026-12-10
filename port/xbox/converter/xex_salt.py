#!/usr/bin/env python3
"""The 34 bytes the maps' page checksums are salted with, read from the player's own default.xex.

    xex_salt.py <default.xex> [<out.bin>]

The salt is the start of the executable's resource section "00" (port/xbox/tools/h3x_hash.py). The XEX2's
headers are plain; its image is compressed ("basic": runs of data, each followed by a run of zeros) and encrypted
with AES-128 in CBC mode (IV 0) under a session key, itself encrypted under the format's published retail key
(the same constant port/sdk/kernel/xex_crypt.c uses). Only the few blocks that hold the section are decrypted, in
pure Python, so the converter needs no other tool and no copy of default.pe.
"""

import struct
import sys

SALT_BYTES = 34
RETAIL_KEY = bytes.fromhex("20B185A59D28FDC340583FBB0896BF91")


class XexError(Exception):
    pass


# --- AES-128, decryption only (FIPS-197) ---------------------------------------------------------------------

def _sboxes():
    sbox = [0] * 256
    p = q = 1
    while True:
        # p runs over GF(2^8)* by multiplication by 3, q over the inverses by division by 3
        p = p ^ ((p << 1) & 0xFF) ^ (0x1B if p & 0x80 else 0)
        q ^= q << 1
        q ^= q << 2
        q ^= q << 4
        q &= 0xFF
        if q & 0x80:
            q ^= 0x09
        x = q ^ ((q << 1) | (q >> 7)) ^ ((q << 2) | (q >> 6)) ^ ((q << 3) | (q >> 5)) ^ ((q << 4) | (q >> 4))
        sbox[p] = (x ^ 0x63) & 0xFF
        if p == 1:
            break
    sbox[0] = 0x63
    inverse = [0] * 256
    for i, v in enumerate(sbox):
        inverse[v] = i
    return sbox, inverse


SBOX, INV_SBOX = _sboxes()


def _mul(a, b):
    result = 0
    while b:
        if b & 1:
            result ^= a
        a = ((a << 1) ^ 0x1B) & 0xFF if a & 0x80 else a << 1
        b >>= 1
    return result


def _expand_key(key):
    words = [list(key[i:i + 4]) for i in range(0, 16, 4)]
    rcon = 1
    for i in range(4, 44):
        t = list(words[i - 1])
        if i % 4 == 0:
            t = [SBOX[t[1]] ^ rcon, SBOX[t[2]], SBOX[t[3]], SBOX[t[0]]]
            rcon = _mul(rcon, 2)
        words.append([a ^ b for a, b in zip(words[i - 4], t)])
    return [sum(words[4 * r:4 * r + 4], []) for r in range(11)]


def aes128_decrypt_block(round_keys, block):
    s = [a ^ b for a, b in zip(block, round_keys[10])]
    for r in range(9, -1, -1):
        # inverse shift rows (the state is column-major: byte 4c + row), inverse sub bytes, add the round key
        s = [INV_SBOX[s[(4 * ((c - row) % 4)) + row]] for c in range(4) for row in range(4)]
        s = [a ^ b for a, b in zip(s, round_keys[r])]
        if r:
            mixed = []
            for c in range(4):
                a0, a1, a2, a3 = s[4 * c:4 * c + 4]
                mixed += [_mul(a0, 14) ^ _mul(a1, 11) ^ _mul(a2, 13) ^ _mul(a3, 9),
                          _mul(a0, 9) ^ _mul(a1, 14) ^ _mul(a2, 11) ^ _mul(a3, 13),
                          _mul(a0, 13) ^ _mul(a1, 9) ^ _mul(a2, 14) ^ _mul(a3, 11),
                          _mul(a0, 11) ^ _mul(a1, 13) ^ _mul(a2, 9) ^ _mul(a3, 14)]
            s = mixed
    return bytes(s)


def _self_test():
    # FIPS-197 appendix C.1
    keys = _expand_key(bytes(range(16)))
    out = aes128_decrypt_block(keys, bytes.fromhex("69c4e0d86a7b0430d8cdb78070b4c55a"))
    if out != bytes.fromhex("00112233445566778899aabbccddeeff"):
        raise XexError("the AES self-test failed")


# --- XEX2 ----------------------------------------------------------------------------------------------------

def _be32(data, at):
    return struct.unpack_from(">I", data, at)[0]


def read_salt(xex):
    """The salt from the bytes of a retail default.xex."""
    _self_test()
    if len(xex) < 0x18 or xex[:4] != b"XEX2":
        raise XexError("default.xex is not an Xbox 360 executable (no XEX2 header)")
    pe_offset, security, count = _be32(xex, 8), _be32(xex, 0x10), _be32(xex, 0x14)
    resources = file_format = base = None
    for i in range(count):
        key, value = struct.unpack_from(">II", xex, 0x18 + 8 * i)
        if key == 0x000002FF:
            resources = value
        elif key == 0x000003FF:
            file_format = value
        elif key == 0x00010201:
            base = value
    if resources is None or file_format is None or base is None:
        raise XexError("default.xex lacks its resource, file format or image base header")
    sections = {}
    size = _be32(xex, resources)
    for k in range((size - 4) // 16):
        entry = resources + 4 + 16 * k
        name = xex[entry:entry + 8].split(b"\0")[0].decode("latin-1")
        sections[name] = (_be32(xex, entry + 8), _be32(xex, entry + 12))
    if "00" not in sections:
        raise XexError("default.xex has no resource section \"00\"")
    address, length = sections["00"]
    if length < SALT_BYTES:
        raise XexError(f"resource section \"00\" is {length} bytes")
    format_size = _be32(xex, file_format)
    encryption, compression = struct.unpack_from(">HH", xex, file_format + 4)
    if compression != 1 or encryption > 1:
        raise XexError(f"default.xex's image is stored in a way this converter does not read "
                       f"(compression {compression}, encryption {encryption})")
    runs = [struct.unpack_from(">II", xex, file_format + 8 + 8 * i) for i in range((format_size - 8) // 8)]
    raw = xex[pe_offset:]
    round_keys = None
    if encryption == 1:
        session_key = aes128_decrypt_block(_expand_key(RETAIL_KEY), xex[security + 0x150:security + 0x160])
        round_keys = _expand_key(session_key)

    def plain(start, end):
        """Bytes start..end of the stored image (the data runs back to back), decrypted."""
        if round_keys is None:
            return raw[start:end]
        out = bytearray()
        for block in range(start & ~15, end, 16):
            if block + 16 > len(raw):
                raise XexError("default.xex ends inside its image")
            text = bytearray(aes128_decrypt_block(round_keys, raw[block:block + 16]))
            if block:
                for b in range(16):
                    text[b] ^= raw[block - 16 + b]
            out += text
        return bytes(out[start - (start & ~15):end - (start & ~15)])

    if plain(0, 2)[:2] != b"MZ":
        raise XexError("default.xex's image does not decrypt to an executable: not a retail Xbox 360 executable")
    want_start = address - base
    want_end = want_start + SALT_BYTES
    salt = bytearray(SALT_BYTES)
    have = 0
    stored = image = 0
    for data_size, zero_size in runs:
        lo, hi = max(image, want_start), min(image + data_size, want_end)
        if lo < hi:
            salt[lo - want_start:hi - want_start] = plain(stored + lo - image, stored + hi - image)
            have += hi - lo
        image += data_size + zero_size
        stored += data_size
        if image >= want_end:
            break
    # (bytes of the section that fall in a run of zeros stay zero)
    if image < want_end:
        raise XexError("resource section \"00\" lies past the end of default.xex's image")
    return bytes(salt)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as f:
        salt = read_salt(f.read())
    if len(sys.argv) > 2:
        with open(sys.argv[2], "wb") as f:
            f.write(salt)
    print(salt.hex())


if __name__ == "__main__":
    main()
