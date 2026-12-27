#!/usr/bin/env python3
"""Decode the 184-byte Z9 linear debug log dump.

Source of truth for layout/address: firmware/sys/native_runtime_layout.h.
Dump example (QEMU gdbstub):
  (gdb) dump binary memory /tmp/z9-debug.bin <Z9_DEBUG_LOG_ADDR> <Z9_DEBUG_LOG_ADDR+184>
Decode:
  python3 tools/debug_decode.py /tmp/z9-debug.bin
  python3 tools/debug_decode.py /tmp/z9-debug.bin --json
"""
from __future__ import annotations
import argparse
import json
import re
import struct
from pathlib import Path

MAGIC = 0x4239445A  # "Z9DB"
VERSION = 1
SLOTS = 8
_LAYOUT = Path(__file__).resolve().parents[1] / 'firmware/sys/native_runtime_layout.h'
def _layout_num(name):
    m = re.search(r'^\s*#define\s+' + re.escape(name) + r'\s+(0x[0-9a-fA-F]+|[0-9]+)', _LAYOUT.read_text(), re.M)
    if not m:
        raise RuntimeError(f'layout constant missing: {name}')
    return int(m.group(1), 0)
LOG_ADDRESS = _layout_num('Z9_DEBUG_LOG_ADDR')
LOG_BYTES = _layout_num('Z9_DEBUG_LOG_BYTES')
HEADER = struct.Struct("<III4B4H")
ENTRY = struct.Struct("<IHBBIII")

SUBSYSTEMS = {
    0x01: "BACKEND", 0x02: "CAPTURE", 0x03: "DCF", 0x04: "C120",
    0x05: "C60", 0x06: "DUAL", 0x07: "LIVE", 0x08: "MENU", 0x09: "BUILD",
}
EVENTS = {
    0x0101: ("BACKEND_FAULT", "a0=fault; a1=(scope<<8)|slot; a2=generation(low32)"),
    0x0102: ("BACKEND_OVERFLOW", "a0=1 init-fail / 2 no-free-slot; a1=active; a2=FRAME_SLOTS"),
    0x0103: ("BACKEND_BAD_META", "a0=present bits (1=e, 2=m); a1=active; a2=retained"),
    0x0104: ("BACKEND_DUPLICATE", "a0=duplicates; a1=slot; a2=active"),
    0x0105: ("BACKEND_CONFLICT", "a0=slot; a1=counter; a2=sequence"),
    0x0106: ("BACKEND_BAD_RAW", "a0=raw_bytes; a1=allocation; a2=dimensions"),
    0x0107: ("BACKEND_CROP_FAIL", "a0=raw_bytes; a1=dimensions; a2=area_or_release"),
    0x0108: ("BACKEND_SLOT_PEAK", "a0=active; a1=new peak; a2=FRAME_SLOTS"),
    0x0109: ("BACKEND_FLOW", "a0=(op<<16)|slot; op 1 retain/2 compose/3 write; a1=depth|(peak_depth<<16); a2=active"),
    0x010D: ("TARGET_STATE", "a0=(mode<<24)|(area<<16)|(kind<<8)|(M+0x298 low8); a1=(photo<<24)|(special<<16)|(grade<<8)|G_RAWREC; a2=0"),
    0x010E: ("FALLBACK_STAGE", "a0=(stage<<24)|(reason<<16)|(mode<<8)|area; a1=fault or raw_bytes; a2=slot/dims; stage 1 target 2 retain 3 compose 4 write 5 prepared 6 other"),
    0x010A: ("TARGET_REJECT", "a0=(mode<<16)|area; a1=reason 1 null/kind 2 C120 JPEG-S 3 policy/area/FINE 4 mode-geometry 5 E-desc-missing; a2=kind/M+0x298/0/dims/0"),
    0x010B: ("WRITE_MISS", "a0=(mode<<16)|jid; a1=(codec<<8)|option or 0xffffffff when live read failed; a2=active slots"),
    0x010C: ("COMPOSE_MISS", "a0=(mode<<16)|jid; a1=active slots; a2=0"),
    0x0901: ("BUILD_BOOT", "a0=debug version; a1=0; a2=0"),
    0x0501: ("C60_RETAIN", "a0=raw_bytes; a1=option; a2=effective_area"),
    0x0502: ("C60_WRITE", "a0=scope; a1=jid; a2=nid"),
    0x0503: ("C60_DISPOSE", "a0=fault; a1=nef_status; a2=jpeg_status"),
    0x0601: ("DUAL_DETECT", "a0=release; a1=role; a2=primary"),
    0x0602: ("DUAL_PRIMARY_PREPARED", "a0=jid; a1=id0; a2=id1"),
    0x0604: ("DUAL_PRIMARY_FAIL", "a0=fault; a1=nef_status; a2=register_rc"),
    0x0605: ("DUAL_SECONDARY_FAIL", "a0=fault; a1=nef_status; a2=register_rc"),
    0x0606: ("DUAL_FALLBACK", "a0=entries; a1=jid; a2=role"),
    0x0607: ("DUAL_STALE_DISPOSE", "a0=stale_jid; a1=role; a2=primary"),
    0x0701: ("LIVE_ADMIT_FAIL", "a0=active; a1=peak; a2=FRAME_SLOTS"),
    0x0702: ("LIVE_SIZE_FAIL", "a0=raw_bytes; a1=codec; a2=option"),
    0x0703: ("LIVE_AUTO_SWITCH", "a0=(mode<<16)|(area<<8)|guard; a1=hs_frames; a2=budget_frames; C60/C120 WARN"),
    0x0704: ("LIVE_AUTO_MISS", "a0=1 info-pending miss / 2 E-latch miss / 3 info-evict / 4 E-evict; a1=key/mode-area/E-low24; a2=size/capacity/evictions"),
    0x0705: ("LIVE_FLOW", "a0=(op<<16)|key; op 1 Tenc(ctx low16)/2 E_alloc(info low16)/3 E_size((kind<<8)|mode)/4 decoder(r low16); a1=depth|(peak_depth<<16); a2=E_alloc(pool<<16|size low16), else 0"),
    0x0706: ("TENC_REJECT", "a0=(mode<<16)|(area<<8)|selector; a1=1 selector/2 info_scope/3 C120 kind/4 C120 release-area-base; a2=kind or C120 base"),
    0x0707: ("TENC_STATE", "a0=(mode<<16)|(area<<8)|selector; a1=(codec<<24)|(budget_before<<16)|(grade<<8)|G_RAWREC; a2=(photo<<24)|(release_getter<<16)|(applied_mode<<8)|info_kind"),
    0x0708: ("TENC_DONE", "a0=(mode<<16)|(area<<8)|selector; a1=(codec<<24)|(budget_after<<16)|(grade<<8)|G_RAWREC; a2=0"),
    0x0709: ("EALLOC_RESULT", "a0=(mode<<16)|(area<<8)|codec; a1=incoming_size low24; a2=mapped_size low24 | (he_star_ready<<24)"),
    0x070A: ("ESIZE_RESULT", "a0=(mode<<16)|(kind<<8)|codec; a1=original_size low24; a2=returned_size low24"),
    0x070B: ("EALLOC_STATE", "a0=(mode<<16)|(area<<8)|codec; a1=(pool<<16)|(budget<<8)|he_star_ready; a2=0"),
    0x0403: ("C120_COMPOSE", "a0=(mode<<24)|(area<<16)|(scope<<8)|slot; a1=raw_bytes; a2=jid"),
    0x0404: ("C120_RETAIN", "a0=raw_bytes; a1=option; a2=area"),
    0x0504: ("C60_COMPOSE", "a0=(mode<<24)|(area<<16)|(scope<<8)|slot; a1=raw_bytes; a2=jid"),
    0x0301: ("DCF_STATE", "a0=(mode<<24)|(photo<<16)|(special<<8)|active; a1=(plan_ok<<24)|(count<<16)|(files<<8)|type; a2=(grade<<24)|(rewritable<<16)|(nef_bytes low16)"),
    0x0302: ("DCF_ITEM", "a0=id; a1=(mode<<24)|(active<<16)|(n<<8)|r_low8; a2=0"),
    0x0303: ("DCF_WRITE", "a0=nef_bytes low24; a1=nef_bytes high8; a2=mode"),
    0x0401: ("C120_NEF_PATCH_FAIL", "a0=fault19; a1=room; a2=header low32 (0/0 when descriptor missing)"),
    0x0402: ("C120_DISPOSE", "a0=fault; a1=nef_status; a2=jpeg_status"),
}


def decode(raw: bytes) -> dict:
    if len(raw) < LOG_BYTES:
        raise ValueError(f"need {LOG_BYTES} bytes, got {len(raw)}")
    raw = raw[:LOG_BYTES]
    magic, next_seq, lost, head, count, version, busy, cur, peak, smax, overflow = HEADER.unpack_from(raw, 0)
    entries = []
    if magic == MAGIC and version == VERSION and count <= SLOTS:
        n = count
        for i in range(n):
            idx = i
            seq, code, sev, flags, a0, a1, a2 = ENTRY.unpack_from(raw, HEADER.size + idx * ENTRY.size)
            if not seq:
                continue
            name, args = EVENTS.get(code, (f"UNKNOWN_{code:04X}", "raw args"))
            entries.append(dict(seq=seq, code=f"0x{code:04X}", name=name,
                                subsystem=SUBSYSTEMS.get(code >> 8, "UNKNOWN"),
                                severity=sev, flags=flags, a0=a0, a1=a1, a2=a2,
                                args=args))
    return dict(valid=(magic == MAGIC and version == VERSION), magic=f"0x{magic:08X}",
                version=version, next_seq=next_seq, lost=lost, busy=busy,
                head=head, count=count, slots=dict(current=cur, peak=peak, max=smax,
                overflow=overflow, full=(smax != 0 and cur >= smax)),
                entries=entries, address=f"0x{LOG_ADDRESS:08X}", bytes=LOG_BYTES)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("dump", type=Path, help="184-byte debug log binary dump")
    ap.add_argument("--json", action="store_true", help="emit JSON instead of table")
    a = ap.parse_args()
    d = decode(a.dump.read_bytes())
    if a.json:
        print(json.dumps(d, ensure_ascii=False, indent=2))
        return 0 if d["valid"] else 1
    if not d["valid"]:
        print("INVALID debug log (magic/version/length mismatch)")
        return 1
    s = d["slots"]
    print(f"debug log @ {d['address']} ({d['bytes']} bytes)  total={d['next_seq']}  stored={d['count']}  lost={d['lost']}  busy={d['busy']}")
    print(f"FRAME SLOTS: current={s['current']} peak={s['peak']} max={s['max']} overflow={s['overflow']} full={s['full']}")
    print(f"entries={len(d['entries'])} (write order, oldest first)")
    for e in d["entries"]:
        print(f"  #{e['seq']:04X} {e['subsystem']}.{e['code'][4:]} {e['name']} sev={e['severity']} "
              f"a0=0x{e['a0']:08X} a1=0x{e['a1']:08X} a2=0x{e['a2']:08X}  [{e['args']}]")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
