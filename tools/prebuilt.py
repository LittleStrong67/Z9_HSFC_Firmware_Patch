import hashlib
import json
import struct

MAGIC = b'Z9PB1'
HEADER = struct.Struct('<5sIII')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encode_delta(original, result):
    n0 = len(original)
    n1 = len(result)
    if n1 < n0:
        raise ValueError('prebuilt result shorter than original')
    n = n0
    runs = []
    i = 0
    while i < n:
        if original[i] == result[i]:
            i += 1
            continue
        start = i
        while i < n and original[i] != result[i]:
            i += 1
        runs.append((start, result[start:i]))
    tail = result[n0:]
    out = bytearray(HEADER.pack(MAGIC, n0, n1, len(runs)))
    for off, data in runs:
        out.extend(struct.pack('<II', off, len(data)))
        out.extend(data)
    out.extend(tail)
    return bytes(out)


def apply_delta(original, blob):
    if len(blob) < HEADER.size:
        raise ValueError('prebuilt resource truncated')
    magic, n0, n1, count = HEADER.unpack_from(blob, 0)
    if magic != MAGIC:
        raise ValueError('bad prebuilt magic')
    if len(original) != n0:
        raise ValueError('prebuilt original length mismatch')
    pos = HEADER.size
    out = bytearray(original)
    for _ in range(count):
        if pos + 8 > len(blob):
            raise ValueError('prebuilt run truncated')
        off, ln = struct.unpack_from('<II', blob, pos)
        pos += 8
        if pos + ln > len(blob) or off + ln > n0:
            raise ValueError('prebuilt run out of range')
        out[off:off + ln] = blob[pos:pos + ln]
        pos += ln
    tail_len = n1 - n0
    if len(blob) - pos != tail_len:
        raise ValueError('prebuilt tail length mismatch')
    out.extend(blob[pos:])
    if len(out) != n1:
        raise ValueError('prebuilt result length mismatch')
    return bytes(out)


def load_meta(root):
    p = root / 'tools' / 'prebuilt.json'
    if not p.is_file():
        return None
    try:
        return json.loads(p.read_text(encoding='utf-8'))
    except Exception as exc:
        raise ValueError('invalid prebuilt.json: ' + str(exc))
