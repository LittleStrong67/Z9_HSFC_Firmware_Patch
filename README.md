# Z9 HSFC Firmware Patch

**版本 0.7.1** · **目标固件：Nikon Z9 5.31 / 5.32** · **2026-12-27**

> **Windows 用户下载：[Windows Portable v0.7.1](https://github.com/LittleStrong67/Z9_HSFC_Firmware_Patch/releases/download/v0.7.1/Z9_HSFC_Firmware_Patch_v0.7.1_Windows_Portable.zip)**
>
> 解压后双击 `启动打包工具.bat`，按提示选择 5.31 / 5.32 和自己的原厂 BIN。
>
> 其他文件与说明：[Releases v0.7.1](https://github.com/LittleStrong67/Z9_HSFC_Firmware_Patch/releases/tag/v0.7.1)
> 可读版本（无需 Markdown 编辑器）：[README.html](README.html)

实验性 Z9 固件补丁，基于 s3lemming 的 z9-mark3-raw 修改。本补丁继承了 C15/C30 与 f2-recall，并调整、裁剪了部分功能。部分代码来自 XinmiaoZhao 的 NikonFirmwarePatch（GPL-3.0-only）；参考 novaglow577-arch 的 nikon-z9-0532；测试使用 WonderLantern 的 z9-qemu。

本项目与尼康无关，仅用于个人研究与上机试用。**刷机有变砖风险**，请先备份并自行承担风险；完整条款见 [LICENSE](LICENSE)、[NOTICE](NOTICE)。

**成熟度：仅个人上机刷机，试用通过，未作广泛验证。**

## 支持范围

| 项目 | 说明 |
|---|---|
| 固件版本 | Nikon Z9 5.31 / 5.32；必须使用同版本的 factory 与 patch，不能跨版本混刷。 |
| HSFC 模式 | C15 / C30 / C60 / C120，支持 RAW 拍摄。 |
| 图像品质 | RAW ONLY / JPEG FINE。 |
| RAW 格式 | HE* / HE / 无损压缩（无损压缩按 HE* 处理）。 |
| 原生菜单 | 用“画质品质HSFC”选择 FINE/RAW，并在“RAW录制”中选择 RAW 格式。 |
| 图像区域 | C60 固定 DX，C120 固定 FX；C15/C30 按拍摄画幅选择 FX/DX。 |
| 双卡备份 | 支持 RAW+RAW、RAW+JPG；连拍张数少于单卡。 |
| 预拍摄 | 支持 RAW 预拍摄，快门释放前时长与原厂规格一致。 |
| C120文件格式 | 支持 HE/HE* RAW；输出固定为 S（4128×2752），L/M 置灰；预拍摄 NEF 的机内“润饰 › NEF (RAW) 处理”暂不可用，且与部分 Adobe 软件存在兼容问题，详见注意事项。 |
| fn 按钮 | 通过 fn 按钮重新调用拍摄功能；释放模式增加 HSFC，可与其他模式切换；HSFC 模式内无法切换。 |

未包含：z9-mark3-raw 自定义声音菜单 / WAV 导入。

### 注意事项

- **HSFC 拍摄或存储完成前，不要修改拍摄设置。** 快门释放结束不代表保存完成；请等待写入/存储指示结束后，再切换品质、格式、画幅、拍照/视频、释放模式或 HSFC 模式。
- **双卡备份**：双卡性能尚未完整验证。
- **C60/C120 仍属实验性功能，尚未完整验证**，请自行测试拍摄、双卡、预拍摄和连拍表现。
- **预拍摄 NEF 暂不支持在相机内“润饰 › NEF (RAW) 处理”中单张处理**；与 Z8 预拍 NEF 为同一已知限制，见[上游 #27](https://github.com/XinmiaoZhao/NikonFirmwarePatch/issues/27)。旧版预拍文件请在电脑上处理。
- **`tools/prebuilt/` 内是构建用预编译增量资源，不是相机固件，不能刷入相机。**
- **C120 该档输出固定为 S（4128×2752），L/M 置灰**；切回普通 NEF 时仍使用先前选定的尺寸。
- **C120 NEF（HE/HE★）在部分 Adobe 软件中可能无法打开**：Lightroom、Camera Raw、DNG Converter 可能无法读取；请先用样片确认。已确认可用：**Nikon NX Studio 1.11.0（尼康工坊）**可正常打开并导出 4128×2752 TIFF，**DxO PhotoLab 8** 可正常打开。重要拍摄建议使用 RAW+JPEG。
- **预拍摄可拍张数显示可能不准确**，不应作为准确依据。
- 长时间高强度拍摄可能发热、掉帧、写入变慢或写卡失败，请注意温度、卡速与剩余空间。
- **通过 fn 按钮可让 HSFC 与其他释放模式快速切换；该用法未经充分测试，机内如何处理未知，可能引起图像错误，请谨慎操作。**

## Windows 工具

Windows Portable 包内含图形界面、prebuilt 资源及自带 Python/numpy，无需安装 Python。

1. 解压后双击 `启动打包工具.bat`
2. 选择 5.31 或 5.32，并选择自己的原厂 BIN
3. 选择新的输出目录，点击开始打包

Windows 工具生成 normal 输出，哈希与上表一致。本仓库同时包含 `build_tool.pyw` 与 prebuilt 资源。

## 升级与刷写

支持 Nikon Z9 5.31（原厂 `Z_9_0531.bin`）与 5.32（原厂 `Z_9_0532.bin`）。

建议先刷对应版本的原厂 factory BIN，让相机正常启动后，再刷 patch。

刷机前请备份存储卡和重要设置，并核对原厂 BIN 的 SHA-256。

### 原厂 BIN 下载

- **5.31**：[TousLesDrivers — Nikon Z9 5.31](https://www.touslesdrivers.com/php/constructeurs/telechargement.php?v_code=84591&v_langue=en) · `Z_9_0531.bin`（约 97.1 MB） · SHA-256 `9c36cd41e190175b6345b0d03501ede6cfeaa892b99b3536fbf24d383391e868`
- **5.32**：[TousLesDrivers — Nikon Z9 5.32](https://www.touslesdrivers.com/php/constructeurs/telechargement.php?v_code=85345&v_langue=en) · `Z_9_0532.bin`（约 97.1 MB） · SHA-256 `2f13e75d38cd5b65da5b1f21a7828bc8a65ab17dc4c1b435b040ee62d2ed1d81`

第三方链接仅供参考，本项目与 TousLesDrivers 无隶属或合作关系，不对链接有效性或下载安全负责；建议优先从 Nikon 官方渠道获取，下载后核对 SHA-256。`build.py` 和 Windows 工具也会校验，不匹配会拒绝。不要使用生成的 patch 作为输入。

## 构建

环境：Ubuntu 24.04 WSL2、aarch64 GCC 13.3 / binutils 2.42、Python 3.10+、numpy。

```bash
python3 -m venv .venv && . .venv/bin/activate
pip install -r requirements.txt

# 5.31
python3 -B tools/build.py --from-source --version 5.31 \
  --stock /path/Z_9_0531.bin --output /path/new-build-531

# 5.32
python3 -B tools/build.py --from-source --version 5.32 \
  --stock /path/Z_9_0532.bin --output /path/new-build-532
```

`--output` 必须是不存在的新目录；输出包含 `Z_9_053X_patch.bin` 与 `build-report.json`。Debug 构建可加 `--debug-menu`（在照相机声音-类型菜单内）。

## 输出校验值

| 目标 | package SHA-256 | 大小 |
|---|---|---:|
| 5.31 | `fd57b5a520a418fe41f6d3aa21dca38aa2177667844d76eeac035fac70b25aa1` | 101,903,907 |
| 5.32 | `d33a6a3e5f0b4392f7087bdb4bb1255ec77c03c96032d97fc98b0ace9643360d` | 101,903,907 |
| 5.31 debug | `a5c148cfb4cebc61c6657c90bfbd04bb33b68dfeb331efd0827e1e6a5e82d047` | 101,913,651 |
| 5.32 debug | `576422b0fadb9caac9cdbee94728b4183e52f110c314b63bcb3dc97084a88a35` | 101,913,651 |

## 风险与免责声明

1. 本项目仅用于个人学习、研究和技术交流，不是 Nikon 官方发布，与 Nikon 及其关联公司无关。
2. 本项目提供的是实验性固件修改工具和补丁，不提供刷机、安装或兼容性服务，不保证可刷入、可启动、可稳定拍摄或适用于任何用途。
3. 刷新或写入修改后的固件存在风险，可能导致相机变砖、无法开机、功能异常、数据或文件丢失、存储卡或相机损坏、保修失效、漏拍及其他损失。
4. 使用本项目即表示你已理解并自愿承担全部风险。请先备份数据，遵守当地法律和 Nikon 条款，不要在不可替代或无权测试的设备上使用。
5. 原厂 BIN 需自行从 Nikon 官方或可信来源获取并核对 SHA-256；本项目不提供原厂 BIN，也不对第三方下载页面负责。
6. 如不同意以上声明，请立即退出。

## 来源与致谢

- 基础项目：[s3lemming/z9-mark3-raw](https://github.com/s3lemming/z9-mark3-raw)
- 部分特性/代码：[XinmiaoZhao/NikonFirmwarePatch](https://github.com/XinmiaoZhao/NikonFirmwarePatch)（GPL-3.0-only）
- 移植参考：[novaglow577-arch/nikon-z9-0532](https://github.com/novaglow577-arch/nikon-z9-0532)
- 测试工具：[WonderLantern/z9-qemu](https://github.com/WonderLantern/z9-qemu)

感谢上述作者及贡献者；本项目与上述项目无隶属或背书关系。

## 版权与许可

本项目是 s3lemming/z9-mark3-raw 的修改版，并包含对 XinmiaoZhao/NikonFirmwarePatch 部分代码的移植和修改。

- 基础项目版权：Copyright (C) 2026 s3lemming and contributors（GPL-3.0-or-later）
- 部分代码来源：Copyright (C) 2026 Xinmiao Zhao and contributors（GPL-3.0-only）
- 本项目修改：Copyright (C) 2026 LittleStrong67 and contributors，2026-12-27
- 合并发布许可证：**GPL-3.0-only**；完整条款见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)。分发时请保留版权声明、修改说明并提供对应源码。

## 最后补充

本项目的文档、功能说明与结论来自个人测试与观察，**测试并不完整，结论不一定正确，仅供参考**。不同相机、固件版本、存储卡、设置和环境可能产生不同结果；请以自身实测为准，并自行评估风险。
