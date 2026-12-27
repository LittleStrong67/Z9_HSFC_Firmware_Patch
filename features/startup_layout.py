"""RX address mapping, resource read-only boundary and startup frame reservation.

Maps the full payload (including feature-appended menu rows), preserves the
original resource RO upper boundary, and reserves the bounded startup-zeroed
frame/settings region together with its native guard page.
"""
import struct


def apply(c):
    # Match the original Z9 build: map the full payload, including feature-
    # appended menu rows/events/classes, not just the compiled code end.
    rx_end = c.payload_end
    c.patch(42994520080, struct.pack('<IIQQQ', 2, 15, c.entry, rx_end, c.entry), None,
            'Explicit authored RX mapping')
    c.patch(42994520288, struct.pack('<Q', c.entry), None,
            'Original resource RO upper boundary')
    size = struct.unpack_from('<Q', c.orig, c.off(1075216616))[0]
    assert size + 42994847744 == 43031711744 and 43031711744 + 8192 + 4096 + 16383 & ~16383 == 43031724032
    c.patch(1075216616, struct.pack('<Q', size + 8192), None,
            'Startup-zeroed D frame plus bounded D+C00 settings/E UI; native extra guard page included, TTBR0 unchanged')
