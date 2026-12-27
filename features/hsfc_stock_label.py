"""Stock HSFC menu labels: RAW (original HSFC NORMAL) row and parent summary.

Applies to the stock HSFC menu (WITH_CUS_HSFC_MENU=1).
The stock HSFC leaf row1 at 0x431f68a0 carries label 0x309 ("JPEG normal");
switch it to original label 0x307 ("RAW").
The stock group summary callback 0x405da9b8 separately chooses parent
right-value label 0xb3c ("NORM") for grade!=0, so patch its `mov w8,#0xb3c`
at 0x405daa38 to `mov w8,#0xd38` ("RAW"), keeping grade==0 label 0xd34.
Only stock mode applies this patch; custom menu is unchanged.

i-menu label patches (confirmed by QEMU screenshots):
0x44cd2180 carries the current/title full label 0x309 ("JPEG standard"); changing
it to 0x307 makes the page title "RAW".  Short-label values observed:
0x5b7=BASIC, 0x5b8=FINE, 0x5b9=NORM; PNG descriptor table entries are indexed directly by short label ID: 0x5b4 L, 0x5b6 S, 0x5b7 BASIC, 0x5b8 FINE, 0x5b9 NORM, 0x5ba RAW+B, 0x5bb RAW+F, 0x5bc RAW+N, 0x5bd RAW. 0x5c0 is an unrelated pencil/edit icon.
The main tile short NORM field is 0x44ccbf80 (table 0x44ccbf30); the option-page
short NORM row is 0x44cd2220 (type-1 short rows at 0x44cd2200: 0x5b8/0x5b9).
Both now use 0x5bd (short RAW icon); 0x5c0 was an unrelated pencil/edit icon and 0x5ba was RAW+B.  The ineffective 0x44d11a78 and 0x44d11a70 fields are absent.
"""
import struct


def apply(c):
    """Patch stock HSFC RAW (original HSFC NORMAL) row/summary labels to RAW."""
    c.patch(0x431f68a0, struct.pack('<I', 0x307), None,
            'Stock HSFC RAW (original HSFC NORMAL) row uses original RAW label0x307')
    c.patch(0x405daa38, struct.pack('<I', 0x5281a708), None,
            'Stock HSFC RAW (original HSFC NORMAL) parent summary uses original RAW right-value label0xd38')
    c.patch(0x44cd2180, struct.pack('<I', 0x307), None,
            'i-menu current/title full NORMAL label -> RAW label0x307 (data only)')
    c.patch(0x44ccbf80, struct.pack('<I', 0x5bd), None,
            'i-menu main-grid short NORM 0x5b9 -> short RAW icon0x5bd (data only)')
    c.patch(0x44cd2220, struct.pack('<I', 0x5bd), None,
            'i-menu option-page short NORM row 0x5b9 -> short RAW icon0x5bd (data only)')
