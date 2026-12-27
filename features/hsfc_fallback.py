"""Stock HSFC fallback format: Z9 fine-byte and ImageInfo-grade hooks.

When HSFC is RAW (original HSFC NORMAL), our policy still owns the custom RAW path; if the
custom path declines and stock takes over, these hooks make stock's format
decision see FINE (fine byte 1, ImageInfo grade 0), so the fallback is written
as FINE JPEG.  HSFC FINE keeps the native fine byte/grade.
"""
def apply(c):
 s=c.symbols; p=c.patch; b=c.branch
 p(0x40D469C0, b(0x40D469C0, s['m3_live_hsfc_fine_stub']), None,
   'Z9 fine-byte thunk: supported HSFC RAW (original HSFC NORMAL) stock fallback sees fine=1 (FINE); FINE/original preserved')
 p(0x4105ED60, b(0x4105ED60, s['m3_native_imageinfo_grade_stub']), None,
   'Z9 ImageInfo-grade thunk: supported HSFC RAW (original HSFC NORMAL) imageinfo sees grade0 (FINE); FINE/other kinds preserved')
