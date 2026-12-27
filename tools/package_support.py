import binascii,hashlib,json,struct
from pathlib import Path
import numpy as np

# Z9 model-specific SHA-1 suffix; the same role as Z8 AUTH_APPEND.
Z9_K8 = bytes.fromhex('aebe03fc95065d70')

def recover_tables(stock):
    """Recover equivalent Z9 XOR tables from the stock BIN alone.

    Uses the known zero window at body+0xB10000 and the embedded T3 table at
    body+0x33ad2e4; no reference tables are shipped.  The returned normalized
    tables are equivalent under container.transform / readback.verify.
    """
    body = stock[32:]
    zero = 0xB10000
    ec = 0x33AD2E4
    if len(stock) < 64 or stock[32:64] != b' ' * 32:
        raise ValueError('Z9 stock body header mismatch')
    if len(body) <= ec + 256 or len(body) <= zero + 0x10000:
        raise ValueError('Z9 stock too short for XOR recovery')
    a = bytes(body[zero + x] ^ body[zero] for x in range(256))
    b = bytes(body[zero + 256 * y] ^ body[zero] for y in range(256))
    partial = bytes(body[ec + x] ^ a[(ec + x) & 255] ^ b[((ec + x) >> 8) & 255] for x in range(256))
    shift = partial[(zero >> 16) & 255] ^ body[zero]
    c = bytes(v ^ shift for v in partial)
    return [np.frombuffer(a, dtype=np.uint8), np.frombuffer(b, dtype=np.uint8), np.frombuffer(c, dtype=np.uint8)]

NAMES=('ex1990_051000.bi', '_tpj01_0210.bin', 'eg1990_053100.bi', 'vr1990_010200.bi', '_gst00_0017.bin', 'li1990_053100.bi')

def sha(b):
    return hashlib.sha256(b).hexdigest()

def read_material(tables_path, integrity_path):
    try:
        t = json.loads(Path(tables_path).read_text(encoding='utf-8'))
        rows = [bytes.fromhex(t[n]) for n in ('T1', 'T2', 'T3')]
        k = bytes.fromhex(json.loads(Path(integrity_path).read_text(encoding='utf-8'))['K8'])
        if any((len(r) != 256 for r in rows)) or len(k) != 8:
            raise ValueError()
    except (ValueError, TypeError, KeyError):
        raise ValueError('Private format material has an unsupported shape') from None
    return ([np.frombuffer(r, dtype=np.uint8) for r in rows], k)

def stock_modules(plain, k):
    body = plain[32:]
    if len(body) < 256 or body[:32] != b' ' * 32 or hashlib.sha1(body + k).digest() != plain[:20]:
        raise ValueError('Original container integrity check failed')
    if struct.unpack_from('>II', body, 32) != (6, 240) or body[40:48] != bytes(8) or body[-14:] != bytes(14):
        raise ValueError('Original directory shape')
    if binascii.crc_hqx(body[:-16], 0) != int.from_bytes(body[-16:-14], 'big'):
        raise ValueError('Original container CRC')
    modules = {}
    cursor = 240
    for i, expected in enumerate(NAMES):
        pos = 48 + 32 * i
        name = body[pos:pos + 16].rstrip(b'\x00').decode('ascii')
        off, n = struct.unpack_from('>II', body, pos + 16)
        if (name != expected and name!='eg1990_053200.bi' and name !='li1990_053200.bi') or off != cursor or n < 2 or (off + n > len(body) - 16) or (body[pos + 24:pos + 32] != bytes(8)):
            raise ValueError('Original module layout')
        m = body[off:off + n]
        if binascii.crc_hqx(m[:-2], 0) != int.from_bytes(m[-2:], 'big'):
            raise ValueError('Original module CRC')
        modules[name] = m
        cursor = off + n
    if cursor != len(body) - 16:
        raise ValueError('Original extent')
    return modules

def get_profile_name(version):
    return {
        '5.31': 'tools/profile-531.json',
        '5.32': 'tools/profile-532.json',
    }[version]
