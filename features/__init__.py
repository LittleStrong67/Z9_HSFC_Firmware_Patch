"""Feature modules for the Z9 patch build.

BuildContext carries the original module bytes, output buffer and patch/branch
helpers.  Each feature module owns one independent group of hooks and appends
its patches through ctx.patch / ctx.branch.  Feature-off builds keep the same
baseline bytes; apply_features() applies enabled modules in a fixed order.
"""
from dataclasses import dataclass
from pathlib import Path
from typing import Callable
import sys


@dataclass
class BuildContext:
    orig: bytes
    out: bytearray
    patches: list
    patch: Callable
    append: Callable
    branch: Callable
    off: Callable
    symbols: dict
    profile: dict
    args: object
    base: int
    entry: int
    output_dir: object
    code_end: int


    @property
    def payload_end(self) -> int:
        """Original Z9 RX mapping: full payload end, including feature appends."""
        return (self.base + len(self.out) + 4095) & ~4095


def apply_features(ctx: BuildContext) -> None:
    _fw = Path(__file__).resolve().parent.parent / 'firmware'
    if str(_fw) not in sys.path:
        sys.path.insert(0, str(_fw))
    from . import hsfc_stock_label
    from . import debug_menu, fn2r_recall, gui_display, hsfc_fallback, hsfc_sound_test, precapture_limit, raw_hooks, startup_layout

    gui_display.apply(ctx)
    if getattr(ctx.args, 'debug_menu', False):
        debug_menu.apply(ctx)
    hsfc_stock_label.apply(ctx)
    hsfc_fallback.apply(ctx)
    raw_hooks.apply(ctx)
    precapture_limit.apply(ctx)
    fn2r_recall.apply(ctx)
    if getattr(ctx.args, 'hsfc_sound_test', False):
        hsfc_sound_test.apply(ctx)
    startup_layout.apply(ctx)
