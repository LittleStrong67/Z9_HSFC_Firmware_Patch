"""Pre-capture READY_MARGIN hook.

The former 0.5 s HE* duration cap (Z9_PRECAPTURE_LIMIT, property getter,
frame-count, menu-refresh and batch publication) was removed.  The READY_MARGIN
call-site hook (0x40f9a254 -> Z9_precapture_ready_margin) is always installed
(Z9_PRECAPTURE_LIMIT_RECAL is fixed to 1); HE* subtracts G_LIMIT, other
settings keep stock 12.
"""
import struct


def apply(c):
    s = c.symbols
    p = c.patch
    b = c.branch
    p(0x40f9a254, b(0x40f9a254, s['Z9_precapture_ready_margin'], True), None,
      'Z9 READY_MARGIN call site -> Z9_precapture_ready_margin; HE* subtracts G_LIMIT, other settings stock 12 (always enabled)')
