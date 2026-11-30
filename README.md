# pvz_95 · 高清版

本项目基于 pvz_perf，在 C++ 业务函数中复刻《植物大战僵尸》95 版。玩法以 95 版可执行文件为准，并与同包原版 1051、英文年度版 1073 交叉核对。[95 版玩法改动总览](docs/95-gameplay.md) · [逐项验证记录](docs/95-version-changes.md)

[普通版源码（main）](https://github.com/YuHao2006/pvz_95/tree/main) · [高清版源码（high-resolution-v4.0.3）](https://github.com/YuHao2006/pvz_95/tree/high-resolution-v4.0.3) · [项目许可](LICENSING.md)

本仓库采用混合许可。首次按新条款发布的 95 版原创增量限非商业使用。详见[许可适用范围](LICENSING.md)。

上游项目为 [pvz_perf](https://github.com/YuHao2006/pvz_perf) 和 [PvZ-Portable](https://github.com/wszqkzqk/PvZ-Portable)。

**高清分支说明：当前高清版（2×／4×）尚未实现按场景动态加载、卸载高清纹理，不属于已完成低显存适配的版本。** 本分支专属的加载策略、显存计算与4×／2×包定位见[高清资源加载与显存说明](docs/high-resolution/resource-loading.md)；该说明不适用于普通版 `main`。

**上游同步基线 `v4.1.12`（`7814aa59`）**（高清版，2026-11-30）。平台表描述上游支持范围。95 各平台以实际构建和验证结果为准。

版本号采用三段规则：**第一个数表示破坏性更新，第二个数表示功能更新，第三个数表示 bug 修复**。兼容性以各版发行说明为准。

已合入上游正式发布标签 v4.1.6。

## 基底发行包与运行方式

| 平台 | 运行方式 |
| --- | --- |
| Windows | x64／ARM64，Vulkan 1.3。ARM64 需要 Windows 11。双击 `start.cmd`。 |
| Linux | x64／ARM64，Vulkan 1.3、X11。从目录内运行 `sh start.sh`。 |
| macOS | Apple Silicon，使用 Metal。解压后打开 `pvz_perf.app`。 |
| iOS | ARM64，使用 Metal。IPA 需适合目标设备的侧载签名。 |
| Android | 一个 APK 同时支持 `arm64-v8a` 和 `x86_64`。启动器使用 Vulkan 1.3 并提供存档工具。 |
| 网页版 | 1200p。按浏览器能力使用 wasm64 WebGPU、wasm64 WebGL 2 或 wasm32 WebGL 2。 |

上游基底发行包：[GitHub Releases](https://github.com/YuHao2006/pvz_perf/releases)。GitHub 程序包需要配套的高清资源。网盘提供四个完整包。完整 Windows ZIP 解压到可写目录后运行 `pvz_perf.exe`；需要兼容的 VC++ x64 运行库。网盘 Android APK 已包含资源，不需要另拷数据包或在手机安装 Java。设备满足系统版本还不够，CPU、驱动和所需图形格式也必须满足对应要求。

原生网盘版分别提供 1200p 和 2400p。Windows 和 Linux 使用裸文件夹，各带一份 `main.pak64`，放在启动脚本旁。游戏从资源里的 `compiled/render-height.txt` 读取分辨率。网页版在 Bilibili Toy 提供 1200p。

**v4.0.0 是破坏性更新，当前存档格式为 DAT64 v5.1 / schema `0x10747`。** 原生版与网页版通过独立的 DataFixerUpper（DFU）模块自动升级历史 DAT64 v4，并修复已确认的旧植物攻击动画卡死。正确的 v5.1 不执行旧植物动画修复扫描；v4.0.2 在读档冷路径恢复已确认的生存换轮卡档，不改变格式。原版 DAT 可用附带转换器手动转换；未发布的 v3、v5.0 中间格式不支持。程序、DFU、shader、PAK64 必须成套更新。见[存档转换](docs/DAT-DAT64-CONVERSION.md)与[发行说明](docs/releases/v4.1.5.md)。

## 设置与存档

- Windows：程序目录的 `data/`。
- Android：通常为 `Android/media/com.openpvz.perf/`，无需额外存储权限。
- 网页：当前网站来源的 IndexedDB，游戏虚拟目录 `/persist/development-v331/`；不是系统文件夹。设置页部分选项和自定义阵型列表另存 localStorage。不同浏览器／网站不共享，清除网站数据会删除进度；可在“自定义无尽”中导出 DAT64。
- Linux：遵循 `PVZ_APPDATA_DIR` 或 XDG 数据目录，详见[资产与运行边界](docs/ASSETS.md)。

`settings.json` 首次创建时自动跟随刷新率；Windows 默认桌面 UI，Android 默认横板 UI。已有配置保留，目标帧率最低 30。横板 UI 在画幅不足时回退桌面布局。音量按滑条值保存并钳制在 0～100。退出时通过游戏菜单保存，安装覆盖或强退不会替未保存的关卡回写进度。

`settings.json` 可设置 `"unlockAllLevels": true`，临时开放全部已实现的小游戏、解谜、生存关卡，并在小游戏选择页显示 Limbo 入口；默认为 `false`。修改后重启生效，不修改用户进度；改回 `false` 后恢复按用户存档解锁。未实现的“自制关卡”占位始终隐藏。

Android HDR 当前禁用，设置项保留但不可启用；Win7 使用 SDR。高清版在 `settings.json` 的 `resolution` 中设置内部渲染范围。默认下限为 800×600，1200p 档的上限为 2800×1200，2400p 档为 5600×2400。窗口和交换链跟随实际显示尺寸；游戏画面超过任一上限时，按比例渲染到上限，再用双线性放大上屏。安卓菜单的横板 UI 在重启后生效，各后端支持范围见[GPU 提交](docs/archive/performance/gpu-submission.md)。

## 基底性能与实现

公开整局对照采用 **Windows 低功耗核心 LP14、用户控制 11x 倍频**。以下是 v3.2.4 对应测量构建的完整无尽结果，不把后续未复测版本自动标成同一成绩：

| 程序 | 绘制 FPS | CPU 时间／绘制帧 |
| --- | ---: | ---: |
| 项目 Vulkan，240 FPS 上限 | 196.736 | 4.552 ms |
| 原版 1073，100 Hz 逻辑 | 43.951 | 20.676 ms |

两边使用同源阵型起点，但渲染器、步长及战斗演化不同；这些是整局观测，不是某个函数的提速倍率。逐秒曲线、原始样本、构建哈希、微基准及手机测量口径集中在[性能总账](docs/archive/performance/perf-fix-ledger.md)，不在首页维护第二套数字。

当前主要机制包括：按类型和动作身份组织的段表、行／格索引、reanim 整数纳秒相位和共享帧缓存、CPU 粒子模拟、离线图集及 UV、上传后释放 CPU 图片、各后端的帧资源复用。已撤回的 GPU 动画求值和线程流水线不属于现行路径。

## 构建入口

正式配置使用 Release／LTO；`out/`、本机依赖、个人存档和临时日志不进入源码仓库。

| 目标 | 入口 |
| --- | --- |
| Windows Vulkan | CMake：`PVZ_RENDER_BACKEND=VULKAN`，输出 `out/x64-win32-vulkan/Release/` |
| Windows 7 OpenGL | `tools/build-win7-opengl.ps1` |
| Windows DX12 | `tools/build-d3d12-game.ps1` |
| Windows 7 DX9 | `tools/build-win7-opengl.ps1 -RenderBackend D3D9` |
| Android | NDK 原生构建后用 `tools/build-android-apk.ps1 -BuildDirectory <tree> -Sign` 打包，详见[Android](docs/android-port.md) |
| Linux Vulkan 源码目标 | `sh tools/build-linux-game.sh x11` 或 `wayland` |
| 鸿蒙 | 根目录 CMake 和 DevEco Studio，详见[鸿蒙构建](docs/harmonyos.md) |
| 网页版（WebGPU／WebGL 2） | `tools/build-web-toy.ps1`；[构建与本地运行说明](tools/wasm/README.md) |

Android 不需要安装 Android Studio；可使用命令行 SDK、NDK、JDK、CMake 和 Ninja。兼容包使用 `PVZ_VULKAN_LEGACY=ON`，必须配套 Android API 24 原生构建；现代包与兼容包不得交叉混用 `.so`、PAK 和 shader。

资源入口为 `assets/definitions/ResourceBuild.pvzbuild`。图集已完成布局缓存位于 `assets/definitions/atlas-cache/`；未证明最优的限时排布如实记录。资源构建链和存档转换器的源码迁至独立开源仓库 [PvzDevTools](https://github.com/YuHao2006/PvzDevTools)，本仓库只附带 `tools/bin/windows-x64/` 中的预编译工具。主 CMake 直接运行 C++ 工具，不通过 Python 构建资源；其他主机可自行构建工具并设置 `PVZ_DEVTOOLS_BIN_DIR`。测试与性能采集脚本继续保留，性能采集位于 `Tests/performance/`。源码构建不要求相邻的原版安装目录。

## 文档与贡献

- [95 版改动调查](docs/95-version-changes.md)。

- [文档索引](docs/README.md)：现行机制和平台说明。
- [历史性能文档](docs/archive/performance/README.md)。
- [原版调查](docs/research/README.md)：1073、Windows Phone、Free 与资源证据。
- [验证说明](docs/validation.md)、[无尽基准](Tests/README.md)、[性能工具](Tests/performance/README.md)。
- [资产与许可边界](docs/ASSETS.md)、[参与开发](CONTRIBUTING.md)。

调查报告不替代当前代码，历史测试不替代新版本验收。临时排障、候选优化和未验证结论不进入公开机制文档。

This product includes portions of the PopCap Games Framework, (c) 2005-2009 PopCap Games, Inc. All rights reserved.
框架许可见 [PopCap Framework License](pvzPerf/SexyAppFramework/PopCap%20Framework%20License.txt)。游戏素材、依赖和外部效果保留各自权利与许可；根目录 LICENSE 不代替它们。

95 版原创增量与此前发布版本的许可范围见 [LICENSING.md](LICENSING.md)。
