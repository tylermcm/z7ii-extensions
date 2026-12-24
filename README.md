# Z7II Extensions

简体中文 | [English](README.en.md) | [快速开始](docs/quick-start.md)

Nikon Z 7II C 1.70 的原生 C 扩展框架，开机自动加载卡上的模块。只需刷入一次宿主固件,之后只需要通过更换卡上模块实现功能更新.

## 当前功能

| 功能                                                     | 说明                                                                                                                                          | 状态        |
| -------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------- | ----------- |
| [取景网格](docs/framing-grid.md)                          | 关闭、2×2、3×3、4×4、黄金分割，支持保存设置                                                                                                | 已实机验证  |
| [曝光图表与水平仪](docs/histogram-horizon.md)             | 照片取景和视频待机、录制可选直方图或亮度波形图。照片水平仪页支持图表同显                                                                      | 已实机验证  |
| [水平仪类型](docs/virtual-horizon.md)                     | 设定菜单可选中央 Type A、边缘标尺 Type B 和原厂 Type C，右侧显示当前样式                                                                      | 已实机验证  |
| [后屏竖拍界面](docs/portrait-ui.md)                       | 照片／视频拍摄信息、音频电平、i 菜单和直方图随相机方向转正                                                                                    | 已实机验证  |
| [倒置照片回放](docs/inverted-playback.md)                 | JPG／NEF 自动转正，播放菜单提供独立开关，默认开启                                                                                             | 已实机验证  |
| [照片拍摄加亮显示](docs/photo-highlights.md)              | LCD 与取景器的独立照片斑马纹，支持两种图案和八档阈值                                                                                          | 已实机验证  |
| [自定义 DISP 页面](docs/custom-disp.md)                   | 照片 LCD 页面开关、四套预设、八项拍摄信息、原厂滚动列表及参数信息页                                                                           | 已实机验证  |
| [焦距显示](docs/focal-length.md)                          | 手动变焦镜头的实时焦距（需电子通信），支持独立 DISP 开关                                                                                      | 已实机验证  |
| [电量百分比显示](docs/battery-percent.md)                 | 照片及视频 LCD 电池框内透明底百分比，全局开关默认关闭                                                                                         | 已实机验证  |
| [解除录像时长限制](docs/movie-recording-limit.md)         | 普通视频突破 29:59，已验证 1080/60p 连续录制 38:52                                                                                            | 已实机验证  |
| [视频慢门](docs/movie-slow-shutter.md)                    | 视频 M 档在 FX 1080p 和 4K 下扩展快门速度，最长 1 秒                                                                                          | 已实机验证  |
| [RAW 视频录制](docs/movie-raw.md)                         | 机内录制 RAW12 ZRV，支持普通视频双录、分段和 CinemaDNG 导出                                                                                   | 已实机验证  |
| [Open Gate 视频](docs/movie-open-gate.md)                 | FX 下机内录制 2058×1372、25p、3:2 视频，可从视频拍摄菜单或 i 菜单选择                                                                        | 已实机验证  |
| [提升视频码率](docs/movie-bitrate.md)                     | 视频拍摄菜单提供八个原厂高画质规格的码率提升。1080p60 运动样片从 50.11 提升至 62.45 Mbps                                                      | 已实机验证  |
| [视频自动方向](docs/video-rotation.md)                    | 开档时锁定方向，写入 MOV／MP4 视频轨元数据                                                                                                    | 已实机验证  |
| [风味灵活颜色](docs/flexible-color.md)                    | 照片 i 菜单支持 SD 卡 NP3 的 B 插槽、实时预览和开机恢复                                                                                       | 已实机验证  |
| [星光视图](docs/starlight-view.md)                        | 在照片实时取景中提亮暗部，方便暗光构图                                                                                                        | 已实机验证  |
| [预拍摄](docs/jpeg-pre-capture.md)                        | 支持 JPEG、RAW＋JPEG 和四档时长，可由半按或 AF-ON 启动，全按沿用同一次 H+ 连拍                                                                | 已实机验证  |
| [陷阱对焦](docs/trap-focus.md)                            | 原厂合焦后自动拍摄，支持按键启动、持续检测和每次拍摄张数                                                                                      | 已实机验证  |
| [自动拍摄](docs/auto-capture.md) | 仿 Z 9：检测到符合大小的主体或指定方向和速度的运动时自动连拍，可设目标区域、张数和间隔 | 待实机验证 |
| [静音拍摄快门声音](docs/shutter-sound.md)                 | 从 SD 卡读取自定义 WAV，支持试听、五档音量和连拍播放设置                                                                                      | 已实机验证  |
| [筛选的播放](docs/filtered-playback.md)                   | 按保护状态、影像类型、评级和日期筛选全屏及缩略图播放                                                                                          | 已实机验证  |
| [AF 区域快捷切换](docs/af-area-shortcut.md)               | 原厂自定义控制中为八个按键分配照片 AF 区域，按一次切换并保持                                                                                  | 已实机验证  |
| [照片 f2 按钮自定义](docs/f2-custom-controls.md)          | 播放、释放模式和删除键可独立改派 Fn1／Fn2 的原厂功能，机身图随焦点高亮                                                                        | 已实机验证  |
| [屏幕截图](docs/screen-capture.md)                        | 在 f2 分配按键，单按保存菜单、实时取景或回放信息，可选 JPEG 和 BMP                                                                                    | 已实机验证  |
| 双击 ISO 快捷切换                                        | 设定菜单提供 ON／OFF 子菜单，右侧显示当前状态。开启后，350 毫秒内双击 ISO 键切换自动／手动 ISO。设置保存在模块加载卡的 `EXTENSIONS/ISO.CFG` | 已实机验证  |
| [U1、U2、U3 扩展设置](docs/user-settings.md) | 通过原厂菜单按档保存和重设照片与视频扩展设置。每个功能在加载卡上保存独立 CFG。 | 已实机验证 |
| [自定义宽区域 AF（C1/C2）](docs/custom-wide-area-af.md)   | 独立调整两个照片 AF 区域的宽度、高度和主体识别，支持 i 菜单、波轮与按键快捷切换                                                               | 已实机验证  |
| [主体跟踪](docs/subject-tracking.md)                      | 照片 AF-C 下直接用半按快门或 AF-ON 开始跟踪，重启自动恢复瞄准框                                                                               | 已实机验证  |
| [AF-C 合焦反馈](docs/afc-focus-feedback.md) | 照片 AF-C 合焦时对焦框变绿，可在原厂蜂鸣音选项选择仅 AF-S、仅 AF-C 或全部 | 已实机验证 |
| [飞机 AF](docs/aircraft-af.md)                            | 照片 AF-S／AF-C 飞机识别，支持自动区域、宽区域及 C1／C2，附离线评估数据                                                                       | 已实机验证  |
| [车辆 AF](docs/vehicle-af.md)                             | 照片 AF-S／AF-C 车辆识别，支持自动区域、宽区域及 C1／C2，附离线评估数据                                                                       | 已实机验证  |
| [USB 外接识别](docs/usb-external-af.md)                   | ZBridge 通过 USB OTG 本地识鸟，支持照片 AF-S／AF-C 的宽区域、自动区域及 C1／C2                                                                | 已实机验证  |
| [照片拍摄状态图标](docs/photo-capture-status.md)          | 在取景中显示像素变化拍摄、预拍摄和陷阱对焦状态                                                                                                | 已实机验证  |
| [导出日志](docs/firmware-version.md#导出日志--export-log) | 在设定菜单保存启动和录像诊断到模块加载卡                                                                                                      | 已实机验证  |
| [鸟类 AF](docs/bird-af.md)                                | 照片 AF-S／AF-C 的自动／宽区域鸟类识别，支持 AF-ON 和可调整尺寸的 C1／C2                                                                      | 已实机验证  |
| [遮挡后找回主体](docs/focus-improvements.md)              | 主体短暂遮挡后辅助找回，照片拍摄菜单提供开关，默认关闭                                                                                        | 已实机验证  |
| [像素变化拍摄](docs/pixel-shift.md)                       | 机身防抖移位拍摄 4／8／16／32 张 NEF，支持机内和尼康工坊合成                                                                                  | 已实机验证  |
| [高级像素偏移合成](docs/advanced-pixel-shift/README.md) | 合成菜单新增「DNG advanced: fast」和「DNG advanced: adaptive」两种格式（亚像素对齐、抗运动合成），并提供 Z 7II NEF 桌面工具。实验性功能（文档为英文）。| 未经实机测试 |
| [Viltrox 镜头元数据](docs/advanced-pixel-shift/LENS_METADATA.md) | 高级 DNG 为 Viltrox AF 35mm F1.2 LAB Z 和 AF 14mm F4.0 Air Z 写入规范镜头名称、LensInfo 及基于 Lensfun 的 DNG 操作码；可选设置 `lens_exif`「Viltrox lens name in NEF」（默认关闭）将 Exif 镜头名称写入 NEF。实验性功能。| 未经实机测试 |
| [WiFi 设置](docs/wifi-settings.md)                        | 统一子菜单，包含地区选择与80 MHz热点开关，支持5 GHz STA与Wi-Fi 5 AP                                                                           | 已实机验证  |
| [FTP 上传](docs/ftp-upload.md)                            | 在同一六宫格勾选两张卡的照片和视频，批量上传，支持 4 MiB 发送缓冲                                                                             | 已实机验证  |
| [浏览器相册](docs/browser-gallery.md)                     | 浏览 CFexpress／XQD 和 SD 照片，按卡槽、星级、保护状态和日期筛选，下载 JPG／NEF 原文件                                                        | 已实机验证  |
| [构图辅助](docs/composition-reference.md)                 | 六格预览选图，支持从浏览器编辑上传，按键在照片取景中叠加参考图并可调整不透明度                                                                | 已实机验证  |
| [菜单本地化](docs/menu-localization.md)                   | 扩展设置支持简体中文、繁体中文和英文标签                                                                                                      | 已实机验证  |
| [菜单帮助](docs/menu-help.md)                             | 扩展菜单行按 ? 键显示原厂样式的帮助，支持简体中文、繁体中文和英文                                                                              | 待实机验证  |

## 已知问题

- 模块放 SD 卡中比放 CFB 卡中开机加载慢,推荐放到 CFB 卡中.
- 原厂回放菜单暂未实现视频方向跟随。支持方向元数据的播放器可按录像方向显示。[视频自动方向](docs/video-rotation.md)
- 预拍摄因为 z7ii 的 cmos 没有双数据通路,在触发预拍摄的时候取景会出现卡顿或跳帧。
- 在预拍摄中,可能出现无法显示此文件,这个是由于预拍摄的图片先注册了后写入,此时因为写入性能不够还没有写入,过一会写入了就能看到了.有些预拍摄的照片写入来不及的会被丢弃。
- 根据反馈的照片进行统计分析, z7ii 的防抖组件精度可能达不到半格位移最佳的 0.5 ± 0.05 像素.请使用前根据你自己的相机进行机内自动标定,并且最好在拍摄之前再跑一遍机内自动标定.参考 [标定指南](docs/IBIS-calibration.md) 。
- 像素变化拍摄记录 14 位未压缩 NEF，机内可合成 TIF、NEFX、JPEG 和 DNG。电脑端也可用 Parsek 合成 NEFX，再用尼康工坊导出。[像素变化拍摄](docs/pixel-shift.md) · [实拍数据对比](docs/pixel-shift-measurements.md) · [下载 Parsek NEFX（Windows x64）](releases/parsek-nefx-gui.exe)
- 启动预拍摄会自动打开 H+ 连拍,静音拍摄;启动像素变化拍摄会自己打开单张拍摄,静音拍摄,防抖.这个是正常正常现象,关闭后会恢复原设置。
- v0.35.0 起可在机内播放 3:2 Open Gate 25p MP4，支持 AAC 音轨。 [Open Gate 回放](docs/movie-open-gate.md#机内回放)
- 4K 慢门视频在机内查看会被倍数播放,请在机外查看. 1080P 慢门视频能正常查看.
- USB 外接识别目前需要使用软件 [ZBridge](https://github.com/JKWTCN/ZBridge) 进行识别,目前 USB 外接识别拍摄的照片需要拔掉 USB 才能在机内查看.

**刷机有风险，请谨慎操作。修改版固件和原生模块可能导致死机、数据丢失、硬件损坏，甚至相机无法启动（变砖），可能需要专业维修。** 已有实机验证不代表所有相机和使用场景均安全。

操作前请备份数据，核对机型、固件版本及文件校验值，确保电量充足，切勿中断固件更新。如果无法理解或接受上述风险，请勿刷入或使用。使用风险由使用者自行承担；本项目不提供任何担保，详见 [MIT 许可证](LICENSE)。

Wi-Fi 设置的[使用限制与风险声明](docs/wifi-settings.md#important-limits-and-risk-notice--使用限制与风险声明)见功能说明。请按实际使用地选择地区；实机测试不构成无线合规认证。

解除录像时长限制后，仍可能因过热停止录像或关机，详见[功能说明](docs/movie-recording-limit.md)。

## 查看模块和宿主固件版本

「设定菜单 → 自定义固件版本」显示模块和宿主版本。使用 `1.70-r4` 或 `1.70-r5` 时，`BIN: SD` 或 `BIN: CFB` 表示本次实际加载模块的卡。 [版本页说明](docs/firmware-version.md)

![宿主固件版本](docs/images/host-firmware-version.jpg)

## 使用

使用扩展前须安装本仓库提供的加载宿主。`1.70-r4` 和 `1.70-r5` 支持从 SD 或 CFexpress Type B 卡加载，旧版宿主从 SD 加载。使用 `1.70-r5` 时，可在同一卡根目录放置配对的 `Z72SLV.BIN`，让鸟类、飞机和车辆 AF 使用副 E6。 [下载 Windows 宿主固件生成器](releases/build-master.exe) · [双 E6 主体 AF](docs/bird-af.md#v0320-双-expeed-6--dual-expeed-6)

如果要自己构建固件升级包的生成方法见[构建](#构建)。

1. 等待存储卡访问结束，关机并取出存储卡。
2. 将 `Z72APP.BIN` 放到要加载的卡根目录。快门音、构图参考和 NP3 等配套文件与模块放在同一张卡。v0.30.0 的设置保存在该卡的 `EXTENSIONS/` 下，升级前请查看[配置说明](docs/quick-start.md#复制模块)。 [下载 Z72APP.BIN](releases/latest/Z72APP.BIN)
3. 装回卡和电池，等待到 i 按键旁边的读取灯灭了再开机。

[最新发布包](releases/latest/) · [版本号](releases/latest/VERSION) · [SHA-256 校验](releases/latest/SHA256SUMS)

双卡都已就绪且都有 `Z72APP.BIN` 时，`1.70-r4` 和 `1.70-r5` 优先加载 SD 上的模块。配置和配套文件始终跟随本次加载模块的卡。

替换或移除模块请完整断电。只加载可信模块。

## 构建

构建组合模块需要 Python 3.12，以及 PATH 中的 LLVM `clang`、`ld.lld`。Clang 须支持 `#embed`。请选择尚未存在的输出文件。

```powershell
python -B extensions/build_modules.py --output artifacts/Z72APP.BIN
```

同时构建副 E6 模块时，添加 `--slave-output artifacts/Z72SLV.BIN`。

`host/` 为宿主源码，`extensions/plugins/` 为功能实现，`extensions/sdk/` 为模块 SDK，包含共享接口和链接脚本。 [构建清单](extensions/build_modules.py)

`1.70-r4` 宿主支持最大 **4 MiB 的 `Z72APP.BIN` 文件**，镜像与 BSS 合计最大 **12 MiB**。

[build-master.exe](releases/build-master.exe)（[SHA-256 校验](releases/SHA256SUMS)）现在生成 `1.70-r5` 双 E6 宿主。程序按 Windows 显示语言自动选择中文或英文，生成完整升级包和 JSON 校验报告。副模块启动已通过 SD 卡实机验证，鸟类和车辆识别的副侧推理已分别在 CFexpress 上通过实机验证。Rust 源码位于 `tools/build-master`。

在 Windows 上使用 Rust 编译桌面程序：

```powershell
Push-Location tools/build-master
cargo build --release
Pop-Location
```

运行 `tools/build-master/target/release/build-master.exe`，选择原版 C 1.70 升级包和新的输出文件名，点击“生成宿主固件”。Windows x64 MSVC 构建使用静态 C 运行库。

使用 Python 3.12 和 LLVM `clang`、`ld.lld`、`llvm-objcopy`、`llvm-nm`，`tools/build-master.py` 从当前宿主源码生成 `1.70-r5` 双 E6 升级包及 JSON 校验报告：

```powershell
New-Item -ItemType Directory -Force artifacts | Out-Null
python -B tools/build-master.py --stock-package "path/to/original/Z7_2_0170.bin" --output artifacts/Z7_2_0170.bin
```

`tools/build.py` 提供相同的 r5 完整升级包构建入口：

```powershell
New-Item -ItemType Directory -Force artifacts | Out-Null
python -B tools/build.py --stock-package "path/to/original/Z7_2_0170.bin" --output artifacts/Z7_2_0170.bin
```

两个入口都从原厂包提取主、副 E6 成员，核对输入、生成的双 E6 镜像及完整输出的 SHA-256，再重新解包核对所有成员。固定头部校验值仅绑定当前 r5 构建；宿主源码变化时会拒绝输出。输出文件必须不存在。仓库不包含原版固件或生成的升级包。

## 许可证

采用 [MIT 许可证](LICENSE)，版权所有 © 2026 JKWTCN。「陷阱对焦」「静音拍摄快门声音」「筛选的播放」和「浏览器相册」使用的补充字形采用单独的[字体许可证](releases/menu-font-license.txt)。高级像素偏移合成的镜头表含有源自 Lensfun 数据库的数据，采用 CC BY-SA 3.0 许可，详见 [NOTICE](NOTICE)。
