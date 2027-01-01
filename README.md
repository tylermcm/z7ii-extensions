<div align="center">

# Z7II Extensions

**为 Nikon Z 7II 扩展自动对焦、照片拍摄、视频录制和无线传输功能**

简体中文 · [English](README.en.md)

[图文安装指南](docs/quick-start.md) · [下载发布包](https://github.com/JKWTCN/z7ii-extensions/releases) · [功能索引](#功能索引) · [常见问题](#常见问题) · [反馈问题](#反馈问题) · [版本记录](Version.md) · [构建](#构建)

</div>

Z7II Extensions 是基于尼康原厂 **C 1.70** 的开源扩展项目。相机开机时，宿主固件从存储卡加载原生 C 模块。安装兼容的宿主后，日常更新只需更换卡上的文件。扩展功能可以从原厂拍摄菜单、i 菜单和自定义按键进入。

> [!WARNING]
> **刷入修改版固件有变砖风险。** 固件和原生模块可能导致死机、数据丢失、硬件损坏，甚至相机无法启动，需要专业维修。实机验证无法覆盖所有机身和使用场景。
>
> 操作前请备份数据，核对机型、固件版本和文件校验值，确保电量充足。切勿中断固件更新，只加载可信模块。若无法理解或接受这些风险，请勿刷入或使用。使用风险由使用者承担，项目不提供任何担保。

## 安装与更新

macOS 用户可在本机[构建 Z7II Tools 和五个独立命令行工具](tools/macos/README.md)。相机从存储卡加载扩展，拍摄时无需运行电脑端工具。

| 当前状态 | 下一步 |
| --- | --- |
| 首次安装，或宿主早于 `1.70-r5` | 按[图文指南](docs/quick-start.md#刷入宿主固件)从原厂 C 1.70 升级包生成并安装 `1.70-r5.1` 宿主，再复制模块。 |
| R5，从 CFexpress Type B／XQD 加载（`BIN: CFB`） | 无需升级宿主，更新卡上的四个 BIN 即可。 |
| R5，从 SD 加载（`BIN: SD`） | **建议[升级到 R5.1](docs/quick-start.md#刷入宿主固件)**，再更新卡上的四个 BIN。 |
| 已安装 `1.70-r5.1` | 只需更新卡上的四个 BIN。 |

请在「设定菜单 → 自定义固件版本」查看实际加载模块的卡。照片和视频的保存位置不影响这项建议。

[下载标准卡载包](https://github.com/JKWTCN/z7ii-extensions/releases) · [工具 SHA-256](releases/SHA256SUMS)

### 复制模块

1. 等待写卡结束，关机并取出电池，再取出存储卡。更换或移除模块前都要完整断电。
2. 解压发布包，将 `Z72APP.BIN`、`Z72MAIN.BIN`、`Z72SLV.BIN` 和 `Z72SMAIN.BIN` 一起放到**同一张卡的根目录**。包内的 `SHA256SUMS` 可用于核对文件。 [卡上文件说明](docs/quick-start.md#复制模块) · [ASPEC 备用路径](docs/card-installation.md#aspec-备用路径)
3. 装回卡和电池，等 i 键旁的存储卡访问指示灯熄灭后再开机。

| 文件                                        | 用途                                                                                      |
| ------------------------------------------- | ----------------------------------------------------------------------------------------- |
| `Z72NPCAL.BIN` | [风味灵活颜色](docs/flexible-color.md) 校准文件。兼容的 NP3 预设放在同卡的 `CUSTOMPC/`。 |
| `SHUTTER1.WAV` 至 `SHUTTER5.WAV`        | 五个 [自定义快门声](docs/shutter-sound.md) 示例，可按需复制。                              |

### 查看模块和宿主固件版本

打开 **设定菜单 → 自定义固件版本**。第一行是模块版本，`BIN: SD` 或 `BIN: CFB` 表示本次实际加载模块的卡。请按机身显示确认宿主版本和加载卡，下面的图片仅作示例。[版本页说明](docs/firmware-version.md)

<img src="docs/images/host-firmware-version.png" alt="自定义固件版本，模块 v0.49.0，宿主 1.70-r5.1，加载卡 CFB" width="460">

## 功能索引

[对焦与识别](#对焦与识别) · [照片拍摄](#照片拍摄) · [取景与显示](#取景与显示) · [视频录制](#视频录制) · [按键与菜单](#按键与菜单) · [回放与传输](#回放与传输)

点击功能名查看菜单路径、适用模式和实机验证记录。部分功能仅适用于照片模式、后屏或特定视频规格。

### 对焦与识别

| 功能                                                             | 说明                                                                                                 |
| ---------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------- |
| [照片 AF 区域模式](docs/photo-af-area.md) | 在 i 菜单分两排选择区域和主体，在[取景顶栏](docs/photo-af-area.md#af-status)查看当前组合。宽区域 S 支持主体识别，AF-C 可选动态区域 S／M／L |
| [鸟类 AF](docs/bird-af.md)                                        | 在自动区域或宽区域搜索鸟身、鸟头和鸟眼，眼点不可靠时沿用鸟头位置                                     |
| [增强人脸识别](docs/enhanced-face-detection.md)                   | 在原厂识别基础上补检人头、人脸和眼点，支持人物自动区域、宽区域和 C1／C2                              |
| [增强动物识别](docs/enhanced-animal-detection.md)                 | 统一开关启用猫狗头部和双眼补检，原厂动物识别优先                                                           |
| [自动主体识别](docs/auto-subject-detection.md) | 照片与视频分别开启，在宽区域 S/L、C1/C2 或自动区域内自动选择人物、猫狗、鸟类、车辆或飞机 |
| [追焦优化](docs/afc-tracking.md)                                  | 照片 AF-C 拍鸟和飞机时减少对焦框回跳，自动区域还可尝试找回鸟头，默认关闭                            |
| [主体识别 AF 防遮挡](docs/subject-af-shield.md)                   | 照片 AF-S、AF-C 核对主体内部的测距点，减少树枝等前景干扰，默认关闭                                   |
| [飞机 AF](docs/aircraft-af.md)                                    | 照片 AF-S／AF-C 飞机识别，支持自动区域、宽区域及 C1／C2，附离线评估数据                              |
| [车辆 AF](docs/vehicle-af.md)                                     | 照片 AF-S／AF-C 车辆识别，支持自动区域、宽区域及 C1／C2，附离线评估数据                              |
| [多主体识别框与宽区域主体切换](docs/subject-af-multiple-boxes.md) | 照片和视频的自动区域、宽区域 L、C1／C2 可显示多主体和双眼框，宽区域可用方向键切换主体 |
| [自定义宽区域 AF（C1/C2）](docs/custom-wide-area-af.md) | 照片和视频分别设置 C1、C2 的宽度、高度和识别主体 |
| [主体跟踪](docs/subject-tracking.md)                              | 照片 AF-C 下直接用半按快门或 AF-ON 开始跟踪，重启自动恢复瞄准框                                      |
| [遮挡后找回主体](docs/focus-improvements.md)                      | 主体短暂遮挡后辅助找回，自定义设定 a14 提供开关，默认关闭                                               |
| [AF-C 合焦反馈](docs/afc-focus-feedback.md)                       | 照片 AF-C 合焦时对焦框变绿。蜂鸣音可按 AF-S 或 AF-C 筛选，AF-C 默认每次半按快门或按住 AF-ON 只响一次 |
| [USB 外接识别](docs/usb-external-af.md)                           | ZBridge 通过 USB OTG 本地识鸟，支持照片 AF-S／AF-C 的宽区域、自动区域及 C1／C2                       |

### 照片拍摄

| 功能                                          | 说明                                                                                                                                                        |
| --------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------- |
| [预拍摄](docs/jpeg-pre-capture.md)             | 半按快门或按 AF-ON 开始缓存，支持 JPEG、RAW＋JPEG 和 RAW，可选 0.3、0.5、0.7 或 1 秒                                                                        |
| [数码增距](docs/digital-teleconverter.md) | 从照片拍摄菜单或 f2 快捷键选择 1.4×、2.0× 中央裁切。JPEG 按裁切尺寸保存，NEF 保留完整 RAW 像素和裁切框。 |
| [释放模式](docs/user-settings.md#释放模式)     | AUTO、P、S、A、M 共用一份设置，开机时恢复单张、连拍档位或自拍及其延迟。可在「设定菜单 → 操作改进」开启「释放模式自动确认」，切换档位无需按 OK。 |
| [C 连拍](docs/c-series.md) | 在照片拍摄菜单开启后可选 C30、C60 和 C120，默认关闭。C30 和 C60 保存 3:2 JPEG，C120 保存 16:9 JPEG。 |
| [H+ 提速](docs/hplus.md) | 机械快门、电子前帘和静音电子快门可分别开启，支持 JPEG、RAW 和 RAW + JPEG。沿用已有的静音提速设置，另两项默认关闭。 |
| [肩屏长曝光倒计时](docs/shoulder-countdown.md) | 使用 `1.70-r5` 或 `1.70-r5.1` 宿主时，1″–30″ 的普通定时曝光自动显示剩余秒数                                                                                           |
| [自拍指示灯](docs/self-timer-lamp.md)          | 可关闭自拍倒计时期间的绿色指示灯，不影响 AF 辅助照明、防红眼或自拍提示音。默认开启。                                                                   |
| [陷阱对焦](docs/trap-focus.md)                 | 合焦后自动拍摄，支持按键启动、持续检测和每次拍摄张数。非 CPU 镜头可用电子测距触发                                                                           |
| [自动拍摄](docs/auto-capture.md)               | 按主体大小、运动方向和速度触发对焦及连拍，可设目标区域、张数和间隔                                                                                          |
| [像素变化拍摄](docs/pixel-shift.md)            | 移位拍摄 4／8／16／32 张 14 位未压缩 NEF，可在机内或尼康工坊合成，支持机内回放合成照片                                                                        |
| [高级像素偏移合成](docs/advanced-pixel-shift/README.md) | 支持 Fast、Adaptive 两种高级 DNG。机内六种格式支持双 E6 合成 |
| [镜头元数据](docs/advanced-pixel-shift/LENS_METADATA.md) | 「补写照片镜头品牌」可按可识别的型号补写新拍 NEF 和 JPEG 的空白 LensMake，默认关闭 |
| [照片 3D LUT](docs/3d-lut.md)                  | 用 [Windows 转换器](releases/cube-to-lut.exe) 生成同名文件对，放入加载卡的 `LUT/`。L01–L16 支持 ISP 取景预览、256³ JPEG 直出、基础照片风格选择及强度调节 |
| [胶片模拟](docs/film-simulation.md)            | 原厂优化校准和 3D LUT 的 JPEG 均可添加胶片颗粒，可调强度、粗细和中间调偏向                                                                                  |
| [柔光](docs/soft-glow.md)                      | 可独立为 JPEG 添加黑柔或白柔，强度分弱、中、强三档                                                                                                          |
| [皮肤柔和](docs/skin-softening.md) | 按本次曝光的脸框局部柔化 JPEG 主图，可选关闭、低、标准、高 |
| [风味灵活颜色](docs/flexible-color.md)         | 在照片 i 菜单中预览加载卡上的 NP3 预设，使用独立的 B 插槽，开机恢复上次选择                                                                                 |
| [静音拍摄快门声音](docs/shutter-sound.md)      | 从加载卡读取自定义 WAV，支持试听、五档音量和连拍播放设置                                                                                                    |

### 取景与显示

| 功能                                               | 说明                                                                                                                                          |
| -------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------- |
| [构图辅助](docs/composition-reference.md)           | 六格预览选图，支持从浏览器编辑上传，按键在照片取景中叠加参考图并可调整不透明度                                                                |
| [取景区域](docs/viewfinder-area.md)                 | LCD 和 EVF 支持七种照片取景遮幅，包括 65:24 XPAN。开启图片裁切后，JPEG 主图和 JPG／NEF 内嵌预览按所选画幅裁切，NEF 保留 RAW 像素和可撤销的裁切框                         |
| [星光视图](docs/starlight-view.md)                  | 在照片实时取景中提亮暗部，方便暗光构图                                                                                                        |
| [照片拍摄加亮显示](docs/photo-highlights.md)        | LCD 与取景器的独立照片斑马纹，支持两种图案和八档阈值                                                                                          |
| [曝光图表与水平仪](docs/histogram-horizon.md) | 照片和视频均可按页选择直方图或亮度波形图，并与水平仪同显 |
| [水平仪样式](docs/virtual-horizon.md) | 在自定义 DISP 中按页选择中央 A、边缘标尺 B 或原厂 C 样式 |
| [取景网格](docs/framing-grid.md)                    | 关闭、2×2、3×3、4×4、黄金分割，支持保存设置                                                                                                |
| [竖拍界面](docs/portrait-ui.md)                     | 照片和视频 i 菜单在后屏和取景器中随相机方向转正，后屏拍摄信息、音频电平和直方图也会旋转                                                       |
| [保持取景器开启](docs/lcd-hold.md) | 在 **设定菜单 → 操作改进** 中启用。选择「仅取景器」模式后，眼睛移开时取景器仍保持开启，到达相机设定的超时时间后自动关闭。 |
| [自定义 DISP 页面](docs/custom-disp.md) | 照片和视频的后屏与取景器各有 5 个页面。左侧预览，右侧触摸滚动并逐项勾选，照片后屏另有参数信息页。 |
| [简易曝光补偿显示](docs/custom-disp.md#simple-exposure-comp-display) | 在自定义 DISP 中按页开启，± 图标旁显示当前曝光补偿值，归零时仍显示 `0.0`。 |
| [焦距显示](docs/focal-length.md) | 按页显示镜头报告的实时焦距，适用于具备电子通信能力的手动变焦镜头。 |
| [手动对焦距离](docs/focus-distance.md)              | 跟随原厂距离条显示米数或 `∞`，支持 MF、AF-S、AF-C 转环和后屏竖拍                                                                           |
| [非 CPU 镜头自定义焦距](docs/non-cpu-lens-data.md) | 按 0.1 mm 步进逐位输入焦距，为 20 个镜头编号分别保存。按住指定按钮转动指令拨盘，可快速切换并查看焦距和最大光圈。 |
| [非 CPU 镜头合焦辅助](docs/non-cpu-focus-assist.md) | 后屏和 EVF 显示框内清晰度，电子测距默认开启，可在中央附近提示前焦或后焦，合焦时显示绿框。支持尼康和反向旋向、f2 长按切换及可常显的 N/R 提示。 |
| [电量百分比显示](docs/battery-percent.md) | 照片和视频可分别按页控制后屏电池图标内的电量百分比。 |
| [控制面板电量显示](docs/control-panel-battery.md)   | 使用 `1.70-r5` 或 `1.70-r5.1` 宿主时，在肩屏电池图标旁显示电量百分比数字，默认关闭                                                                         |
| [照片拍摄状态图标](docs/photo-capture-status.md)    | 在取景中显示像素变化拍摄、预拍摄和陷阱对焦状态                                                                                                |

### 视频录制

| 功能                                             | 说明                                                                           |
| ------------------------------------------------ | ------------------------------------------------------------------------------ |
| [Open Gate 视频](docs/movie-open-gate.md)         | FX 下机内录制 2058×1372、3:2 视频，视频拍摄菜单与 i 菜单提供 1372P 25、30、50 |
| [1080P25P N-Log 内录](docs/movie-nlog.md)        | 无需 HDMI，录制 12 位 4:2:2 NLC，使用 [ztools](https://github.com/JKWTCN/ztools) 导出无损 MKV |
| [RAW 视频录制](docs/movie-raw.md)                 | 机内录制 RAW12 ZRV，支持普通视频双录、分段和 CinemaDNG 导出                    |
| [视频慢门](docs/movie-slow-shutter.md)            | 视频 M 档在 FX 1080p 和 4K 下扩展快门速度，最长 1 秒                           |
| [解除录像时长限制](docs/movie-recording-limit.md) | 普通视频突破 29:59，已验证 1080/60p 连续录制 38:52                             |
| [录制正计时](docs/movie-record-countup.md)       | 视频拍摄菜单开关，默认关闭。开启后，每段录像从 00:00 开始显示已录时长          |
| [提升视频码率](docs/movie-bitrate.md)             | 视频拍摄菜单提供八个原厂高画质规格及三个 1372P 档位的码率提升                  |
| [视频自动方向](docs/video-rotation.md)            | 每个 MOV／MP4 文件开档时锁定方向，写入视频轨元数据                             |

### 按键与菜单

| 功能                                                     | 说明                                                                                |
| -------------------------------------------------------- | ----------------------------------------------------------------------------------- |
| [照片 f2 按钮自定义](docs/f2-custom-controls.md)          | 方向键、OK、播放键、释放模式键和删除键可独立分配功能，机身图随焦点高亮              |
| [照片对焦快捷键](docs/f2-custom-controls.md#对焦模式切换与白框回中) | 13 个按键可分配 AF-S／AF-C 一键切换。自动区域 AF 下，按摇杆中央可调出白框或让白框回中 |
| [视频 AF 区域与主体识别](docs/photo-af-area.md#视频-af-区域模式) | 通过拍摄菜单、双排 i 菜单或拨盘选区域。支持视频 AF-S／AF-C／AF-F、独立人脸和动物增强开关，以及独立的 C1／C2 预设。 |
| [视频 g2 自定义控制](docs/g2-custom-controls.md) | 可为 12 个按键分别选择要循环切换的对焦模式（AF-S、AF-C、AF-F）。自动区域 AF 下可用摇杆调出跟踪框或让白框回中。视频分配与照片 f2 分开保存。 |
| [AF 区域与主体快捷切换](docs/af-area-shortcut.md) | 为照片 f2 或视频 g2 按键指定固定区域或区域循环。照片 f2 也可单独循环切换主体识别 |
| [按住 AF 区域 + AF-ON](docs/af-area-shortcut.md#hold-for-another-area-and-af-on--按住切换区域并对焦) | 按住按键时使用另一个 AF 区域并对焦，松开后恢复。尚未经过实机验证 |
| 双击 ISO 快捷切换                                        | 在自定义设定 f13 开启后，350 毫秒内双击 ISO 键可切换自动和手动 ISO                         |
| [菜单位置与编号](docs/native-menu-placement.md)           | 扩展项位于相关原厂项目旁，自定义设定中使用原厂样式的字母编号，后续项目自动顺延      |
| [我的菜单](docs/my-menu.md)                               | 在原厂「我的菜单」中收藏、删除和排序扩展项，收藏和顺序保存在模块加载卡              |
| [U1、U2、U3 扩展设置](docs/user-settings.md)              | 通过原厂菜单按档保存和重设照片与视频扩展设置                                        |
| [屏幕截图](docs/screen-capture.md) | 用 f2 截取照片取景、菜单和回放，用 g2 截取视频待机和菜单，支持 Open Gate、JPEG 和 BMP |
| [菜单惯性滚动](docs/menu-scroll.md)                       | 在 **设定菜单 → 操作改进** 中开启「优雅动画」后，竖向列表可连续滑动，轻触即可停下。默认关闭。 |
| [菜单帮助与数值显示](docs/menu-help.md)                   | 照片拍摄、自定义设定和设定菜单提供机内 `?` 帮助，部分设置以原厂样式的图片显示当前值             |
| [菜单本地化](docs/menu-localization.md)                   | 扩展设置支持简体中文、繁体中文和英文标签                                            |
| [功能开关](docs/feature-modules.md)                       | 在设定菜单逐项勾选或批量启停 62 项扩展，拔插电池后应用                               |
| [导出日志](docs/firmware-version.md#导出日志--export-log) | 将启动、对焦框和录像等诊断信息保存到模块加载卡                                      |
| [相机 USB 模块管理](docs/developer-mode.md#在-ztools-里通过-usb-管理正式模块) | 开启开发者模式，用 Windows 版 [ztools](https://github.com/JKWTCN/ztools) 查看每张卡的模块版本，升级、卸载或重装启动卡上的正式模块，也可[读写双卡文件](docs/usb-files.md#在-ztools-里管理双卡文件)。 |
| [开发者模式](docs/developer-mode.md) | 默认关闭。通过 USB 上传并校验主副 E6 模块，重启一次即可切换试用包。用 [agent usb 开发者模式调试 skill](docs/developer-mode.md#agent-usb-开发者模式调试-skill)自动排队、切包、采集并回到稳定组合。支持[查看诊断、下载异常记录和通过命令行读取双卡文件](docs/usb-files.md)。 |

### 回放与传输

| 功能                                     | 说明                                                                                   |
| ---------------------------------------- | -------------------------------------------------------------------------------------- |
| [播放和菜单保持 LCD 显示](docs/lcd-hold.md) | 在 **设定菜单 → 操作改进** 中分别开启。使用「自动显示开关」模式时，遮住眼感应器仍可在后屏上播放或查看 MENU 菜单。 |
| [倒置照片回放](docs/inverted-playback.md) | JPG／NEF 自动转正，播放菜单提供独立开关，默认开启                                      |
| [连拍分组回放](docs/burst-playback.md)    | 缩略图按连拍分组，全屏用副选择器左右切组、上下逐张查看，重启后保留分组                 |
| [筛选的播放](docs/filtered-playback.md)   | 按保护状态、影像类型、评级和日期筛选全屏及缩略图播放                                   |
| [浏览器相册](docs/browser-gallery.md)     | 浏览 CFexpress／XQD 和 SD 照片，按卡槽、星级、保护状态和日期筛选，下载 JPG／NEF 原文件 |
| [安卓互传](docs/android-transfer.md) | 在回放 i 菜单发送单张 JPEG，或在设定菜单多选，用手机系统互传接收原图 |
| [FTP 上传](docs/ftp-upload.md)            | 在同一六宫格勾选两张卡的照片和视频，批量上传，支持 4 MiB 发送缓冲                      |
| [Wi-Fi 设置](docs/wifi-settings.md)       | 选择地区和 80 MHz 热点开关，支持连接 5 GHz 网络和创建 Wi-Fi 5 热点                     |

请按实际使用地选择 Wi-Fi 地区。实机测试不构成无线合规认证，使用前请阅读 [Wi-Fi 使用限制与风险声明](docs/wifi-settings.md#important-limits-and-risk-notice--使用限制与风险声明)。

## 常见问题

### 换了模块，为什么还是旧版本？

两张卡都已就绪且都有 `Z72APP.BIN` 时，r5.1 优先 CFexpress／XQD，r5 优先 SD。请在版本页查看 `BIN: CFB` 或 `BIN: SD`。r5.1 请配合 v0.49.0 或更新的模块，可直接按 MENU 唤醒并加载扩展。

如果某项扩展造成严重异常，可以先在[功能开关](docs/feature-modules.md)中取消勾选该项，拔插电池后复查。要临时停用所有卡载模块，请完整断电后移走两张卡上的 `Z72APP.BIN`。宿主固件仍保留在机身中。

### 设置和日志保存在哪里？

配置和配套文件跟随**本次加载模块的卡**，更改主插槽不会改变保存位置。首次保存设置或导出日志时，相机会自动创建目录。

| 加载卡文件系统 | 双击 ISO 设置          | 诊断日志                    |
| -------------- | ---------------------- | --------------------------- |
| exFAT          | `EXTENSIONS/ISO.CFG` | `EXTENSIONS/Z72DGnnn.LOG` |
| FAT32          | `Z72EXT/ISO.CFG`     | `Z72EXT/Z72DGnnn.LOG`     |

若 FAT32 卡上仍有旧的 `EXTENSIONS/`，或原先只使用 `Z72APP.CFG`，请先备份，再按 [配置迁移说明](docs/quick-start.md#配置目录) 处理。

### 为什么开启预拍摄后取景会跳帧，回放也看不到照片？

[预拍摄](docs/jpeg-pre-capture.md) 会临时开启静音拍摄和 H+ 连拍，取景可能卡顿或跳帧。部分照片在写入完成前已出现在回放列表中，可能暂时提示「无法显示此文件」。请等写卡结束后再查看。**写入速度不足时，部分预拍帧可能丢失。** 关闭预拍摄后，相机会在本轮连拍和写卡结束后恢复原设置。

### 像素变化拍摄前需要做什么？

不同机身的防抖位移精度有差异，半像素步进可能偏离目标范围（0.5 ± 0.05 像素）。建议首次使用前完成 [机内自动标定](docs/IBIS-calibration.md)，重要拍摄前再标定一次。启用后相机会临时切换到单张拍摄，并开启静音拍摄和防抖，关闭后恢复原设置。

机内可合成 TIF、NEFX、JPEG 或 DNG。电脑端也可用 [Parsek NEFX（Windows x64）](releases/parsek-nefx-gui.exe) 合成 NEFX，再用尼康工坊导出。

### 视频规格和回放有哪些限制？

- **Open Gate** 使用 FX。先停止录像，关闭 RAW 视频、N-Log 内录和视频慢门，再到「画面尺寸／帧频」选择 1372P 档位。机内支持回放 25p、29.97p 和 50p 的 Open Gate MOV，以及 25p 的 Open Gate MP4。[50p 录制](docs/movie-open-gate.md#50p-录制) · [机内回放](docs/movie-open-gate.md#机内回放)
- **RAW 视频** 的有效实拍帧比例受场景和持续写速影响，默认超时会复制上一帧。将首段 `.ZRV` 拖入 [Windows 转换器](releases/ZRV-CinemaDNG.exe) 可合并续段并导出 CinemaDNG。
- **慢门与方向**。4K 慢门录像在机内可能加速播放，1080p 慢门录像可正常回放。原厂回放不会跟随方向元数据旋转，请用支持该元数据的外部播放器查看。
- **长时间录像** 仍可能因过热停止或关机。请先阅读 [解除录像时长限制的注意事项](docs/movie-recording-limit.md)。

### 使用 USB 外接识别后如何回放？

[USB 外接识别](docs/usb-external-af.md) 需要配合 [ZBridge](https://github.com/JKWTCN/ZBridge) 使用。拍摄后请等待写卡完成，断开 USB 连接后即可在机内查看照片。

## 反馈问题

如果问题发生后仍能操作菜单，请在关机前选择 「设定菜单 → 导出日志」（位于「自定义固件版本」下方），查看右侧的保存结果。到加载卡的配置目录中找到本次生成的 `Z72DGnnn.LOG`。

如果相机无响应，请在重新开机后尽早导出。若原厂保存了异常记录，请一并保留同编号的 `EXMASnnn.LOG` 和 `EXSLAnnn.LOG`（如有），并核对记录中的 UTC 时间。

在 [GitHub Issues](https://github.com/JKWTCN/z7ii-extensions/issues) 反馈时，建议附上模块和宿主版本、加载卡、拍摄模式、复现步骤、预期和实际表现。若有日志，请先检查内容再公开上传。[日志字段说明](docs/firmware-version.md#导出日志--export-log)

## AF 模型训练

鸟类、飞机、车辆、人物和猫狗的训练与数据增强脚本，附公开数据下载和离线评估说明。 [AF 模型训练](docs/af-model-training.md)

## 构建

### 卡载模块

构建组合模块需要 Python 3.12，以及 PATH 中的 LLVM `clang`、`ld.lld`。Clang 须支持 `#embed`。请选择尚未存在的输出文件。

```powershell
python -B extensions/build_modules.py --output artifacts/release-modules/Z72APP.BIN --slave-output artifacts/release-modules/Z72SLV.BIN
python -B tools/build_ad_card_host.py --baseline releases/latest --modules-dir artifacts/release-modules --output-dir artifacts/card-release
```

`host/` 为宿主源码，`extensions/plugins/` 为功能实现，`extensions/sdk/` 为模块 SDK，包含共享接口和链接脚本。 [构建清单](extensions/build_modules.py)

第一条命令构建主、副功能镜像。第二条生成两个卡载入口，并将四个 BIN、配套资源及校验文件写入标准卡载包目录。 [包内文件说明](docs/card-installation.md)

### 宿主固件

[build-master.exe](https://github.com/JKWTCN/z7ii-extensions/releases/latest/download/build-master.exe)（[SHA-256 校验](https://github.com/JKWTCN/z7ii-extensions/releases/latest/download/build-master.exe.sha256)）现在生成 `1.70-r5.1` 双 E6 宿主。程序按 Windows 显示语言自动选择中文或英文，生成完整升级包和 JSON 校验报告。副模块启动已通过 SD 卡实机验证，鸟类和车辆识别的副侧推理已分别在 CFexpress 上通过实机验证。Rust 源码位于 `tools/build-master`。

在 Windows 上使用 Rust 编译桌面程序。

```powershell
Push-Location tools/build-master
cargo build --release
Pop-Location
```

运行 `tools/build-master/target/release/build-master.exe`，选择原版 C 1.70 升级包和新的输出文件名，点击“生成宿主固件”。Windows x64 MSVC 构建使用静态 C 运行库。

使用 Python 3.12 和 LLVM `clang`、`ld.lld`、`llvm-objcopy`、`llvm-nm`，`tools/build-master.py` 从当前宿主源码生成 `1.70-r5.1` 双 E6 升级包及 JSON 校验报告。

```powershell
New-Item -ItemType Directory -Force artifacts | Out-Null
python -B tools/build-master.py --stock-package "path/to/original/Z7_2_0170.bin" --output artifacts/Z7_2_0170.bin
```

也可以在上面的命令中使用 `tools/build.py`，沿用示例里的参数。

两个入口都从原厂包提取主、副 E6 成员，核对输入、生成的双 E6 镜像及完整输出的 SHA-256，再重新解包核对所有成员。固定头部校验值仅绑定当前 r5.1 构建；宿主源码变化时会拒绝输出。输出文件必须不存在。仓库不包含原版固件或生成的升级包。

## 许可证

采用 [MIT 许可证](LICENSE)，版权所有 © 2026 JKWTCN。「陷阱对焦」「静音拍摄快门声音」「筛选的播放」和「浏览器相册」使用的补充字形采用单独的[字体许可证](releases/menu-font-license.txt)。高级像素偏移合成的镜头表含有源自 Lensfun 数据库的数据，采用 CC BY-SA 3.0 许可，详见 [NOTICE](NOTICE)。
