"""Native HE pre-capture backend, geometry, codec and frame-lifecycle hooks.

Installs retain/compose/write/photo-completion/free/geometry/codec hooks for
the C15/C30/C60/C120 HSFC capture path.  Frame admission, policy resolution and
private NEF composition stay in native_he_backend.c and related modules.
"""


def apply(c):
    s = c.symbols
    p = c.patch
    b = c.branch

    p(1089131076, b(1089131076, s['hook_retain']) + bytes.fromhex('1f2003d51f2003d5'), None,
      'Retain E only for admitted committed RAW setting')
    p(1089165464, b(1089165464, s['hook_compose'], True), None,
      'Original JPEG compose then private native NEF')
    p(1089107736, b(1089107736, s['hook_write'], True), None,
      'Admitted RAW-only or RAW+JPEG writer; native JPEG fallback is reported as RAW failure')
    p(1080861944, b(1080861944, s['m3_probe_photo_completion'], True), None,
      'Only original photo-completion event2 at RAW-only owned WRITING job is deferred until successful commit and JPEG reservation cancellation; original payload and dispatcher/guards preserved')
    p(1090861180, b(1090861180, s['m3_probe_native_free']), None,
      'Original E free observer and generation cleanup')
    p(1090909540, b(1090909540, s['m3_hsfc_geometry_mode']), None,
      'Existing C15/C30 DX native HE geometry mapping')
    p(1090937896, b(1090937896, s['m3_auxiliary8_gate']), None,
      'Scoped C15/C30 RAW auxiliary8 original initializer; original fallback and all registers/NZCV preserved')
    p(1089154120, b(1089154120, s['m3_native_preview_parameters'], True), None,
      'RAW-only original NEF preview RC; RAW+JPEG/JPEG fine-normal unchanged')
    p(1089067156, b(1089067156, s['m3_codec_tenc_config'], True), None,
      'Original Tenc config first; committed HE-star in guarded FX/DX C15/C30 image-info contract')
    p(1089015988, b(1089015988, s['m3_codec_tenc_config'], True), None,
      'Second original Tenc initializer uses the same guarded HE-star bridge')
    p(1090861108, b(1090861108, s['hook_codec_alloc'], True), None,
      'Exact E factory original HE request/pool39/FX or DX image-info scope changes to matching HE-star allocation')
    for pc in [1089067204, 1090109524, 1090114120]:
        p(pc, b(pc, s['m3_codec_E_size'], True), None,
          'Native E size accounting follows selected HE-star; original non-HE request sizes unchanged')
    p(1089130800, b(1089130800, s['hook_codec_decoder']), None,
      'Packet-qualified HE-star decoder; all other GPR/NZCV preserved')
    # HUD remaining buffer-publish hook disabled; code kept in native_buffer_publish.c.
    # p(1090111316, b(1090111316, s['m3_native_buffer_publish'], True), None,
    #   'Original buffer publication unchanged first; enqueue GUI24 when native adjusted availability changes')
