#ifndef Z9_TARGET_VAS_H
#define Z9_TARGET_VAS_H

/* Z9 固件版本地址开关
 * ------------------------------------------------------------------
 * 默认按 5.32 编译；编译时加 -DZ9_FW_531 即切换为 5.31 地址。
 *
 * 5.31 与 5.32 的 MAIN payload 差异（逐地址核对，222+48 个地址）：
 *   - 0x4085d000..0x40879000 代码区在 5.31 整体前移 168 字节（-0xA8），
 *     5.32 在该区插入了 168 字节；
 *   - 0x410db000..0x410e5000 代码区在 5.31 整体后移 8 字节（+8）；
 *   - 其余地址（含全部 66 个 patch 点 VA、链接符号、菜单模板、
 *     0xA02xxxxx 别名窗口）两版完全一致，无需开关。
 *
 * 注意：0x403e74a8 / 0x403e74ac / 0x403e74d8 / 0x40d57380 是固件自身
 * 的跳转stub，VA 两版不变（stub 内部分支编码指向 +8 新区），调用其 VA
 * 的代码无需任何改动。
 * ------------------------------------------------------------------ */

#if defined(Z9_FW_531)
/* ---- 5.31：0x4085/0x4087 区统一 -0xA8 ---- */
#define Z9VA_4085D7A0 0x4085d6f8u /* native_he_backend.c: 按 id 取提交对象 */
#define Z9VA_4085D93C 0x4085d894u /* native_he_backend.c: 对象提交/校验 */
#define Z9VA_4085DB14 0x4085da6cu /* native_he_backend.c: 取消任务 */
#define Z9VA_4085EEA0 0x4085edf8u /* native_he_backend.c: 取对象名 */
#define Z9VA_40860208 0x40860160u /* native_he_backend.c: 提交前 void(void) */
#define Z9VA_40860224 0x4086017cu /* native_he_backend.c: 提交后 void(void) */
#define Z9VA_4086318C 0x408630e4u /* native_he_backend.c: 注册数据库条目 */
#define Z9VA_40867768 0x408676c0u /* native_he_backend.c: 注册成功回调 */
#define Z9VA_408786C4 0x4087861cu /* native_he_backend.c: 0xa04ad1f30 服务调用 */
#define Z9VA_40878744 0x4087869cu /* native_he_backend.c: 0xa04ad1f30 服务调用 */
/* ---- 5.31：0x410d/e 区统一 +8 ---- */
#else
/* ---- 5.32 原始值 ---- */
#define Z9VA_4085D7A0 0x4085d7a0u
#define Z9VA_4085D93C 0x4085d93cu
#define Z9VA_4085DB14 0x4085db14u
#define Z9VA_4085EEA0 0x4085eea0u
#define Z9VA_40860208 0x40860208u
#define Z9VA_40860224 0x40860224u
#define Z9VA_4086318C 0x4086318cu
#define Z9VA_40867768 0x40867768u
#define Z9VA_408786C4 0x408786c4u
#define Z9VA_40878744 0x40878744u
#endif

#endif /* Z9_TARGET_VAS_H */
