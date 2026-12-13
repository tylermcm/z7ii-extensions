# 版本更新 / Version history

<!-- 发布流程会把下方标记之间的宿主固件要求放到每份 Release 说明开头。更新要求时编辑段落正文，保留两条标记。 -->

<!-- release-compatibility:start -->

## 兼容性要求 / Host firmware requirements

建议更新到 `1.70-r5`宿主, `1.70-r5`增加了对另外一颗 e6 的控制. [快速开始](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/quick-start.md)

当前 v0.35.0 主模块支持 `1.70-r4` 和 `1.70-r5` 宿主。要让鸟类、飞机、车辆 AF 和增强人脸识别使用副 E6，需使用 `1.70-r5`，并在同一卡根目录放置配对的 `Z72APP.BIN` 和 `Z72SLV.BIN`。 [快速开始](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/quick-start.md)

USB 外接识别请下载 ZBridge。 [下载与连接说明](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/usb-external-af.md)

We recommend updating to host firmware `1.70-r5`, which adds support for controlling the second EXPEED 6 processor. [Quick Start](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/quick-start.md#english)

The v0.35.0 main module supports host firmware `1.70-r4` and `1.70-r5`. To use the second EXPEED 6 for Bird, Aircraft, Vehicle AF, or Enhanced face detection, use `1.70-r5` and place matching `Z72APP.BIN` and `Z72SLV.BIN` files in the root of the same card. [Quick Start](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/quick-start.md#english)

For USB external recognition, install ZBridge. [Download and setup](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/usb-external-af.md#english)

<!-- release-compatibility:end -->

<!-- 将新版本放在宿主固件要求下方、已有版本上方，使用 `## vX.Y.Z` 或 `## vX.Y.Z-preview.N` 作为标题。 -->

## v0.35.0

- 照片和视频拍摄菜单的扩展设置可随 U1、U2、U3 保存。每个项目在加载卡上使用独立 CFG。 [U 档扩展设置](docs/user-settings.md)
- Photo and movie extension settings can now follow U1, U2, and U3. Each extension uses a separate CFG on the module card.  [U-mode extension settings](docs/user-settings.md#english)
- 新增 3:2 Open Gate MP4 的机内回放，支持 2058×1372 和 2070×1380 的 25p 影片及其 AAC 音轨。已在 Z 7 II 上确认当前 OG 档位的画面和声音正常。 [Open Gate 回放](docs/movie-open-gate.md#机内回放)
- Added in-camera playback of 3:2 Open Gate MP4 movies at 2058×1372 or 2070×1380, both at 25p, with AAC audio. Picture and sound for the current OG recording mode were verified on a Z 7 II. [Open Gate playback](docs/movie-open-gate.md#in-camera-playback)
- 修复安装电池手柄后，开启电量百分比却显示 `0%` 或原厂电量条的问题。后屏显示当前供电槽的百分比，保留原厂 A／B 标记。已通过 Z 7 II 实机验证。 [电量百分比显示与实机照片](docs/battery-percent.md#battery-grip--手柄电量)
- Fixed incorrect battery percentage display with a battery grip attached. The rear LCD shows the active battery's percentage alongside the native A or B label. Verified on a Z 7 II. [Battery percentage display and on-camera photos](docs/battery-percent.md#battery-grip--手柄电量)
- 新增 RAW 内录取景图标。启用时显示白色，首帧写入后自动变红，停录后恢复白色。已通过 Z 7 II 实机验证。 [RAW 取景图标与实机照片](docs/movie-raw.md#取景图标--live-view-icon)
- Added a RAW recording icon to movie live view. It appears in white when RAW is enabled, turns red after the first RAW frame is written, and returns to white when recording stops. Verified on a Z 7 II. [RAW live view icon and on-camera photos](docs/movie-raw.md#取景图标--live-view-icon)
- 修复照片回放中从闪光拍摄数据页切到优化校准数据页时卡死的问题。已在 Z 7 II 实机确认信息切页、左右换图和电影菜单子页进出正常。
- Fixed a freeze when switching from Flash Data to Picture Control Data during photo playback. Information-page navigation, photo browsing, and movie submenus were verified on a Z 7 II.
- 原厂「蜂鸣音选项」新增「对焦提示音」，可选「仅 AF-S」「仅 AF-C」或「全部」。已通过 Z 7 II 实机验证。 [使用说明与菜单截图](docs/afc-focus-feedback.md#对焦提示音--focus-beep)
- Added **Focus beep** to the camera's **Beep options**, with AF-S only, AF-C only, or both. Verified on a Z 7 II. [Guide and on-camera screenshots](docs/afc-focus-feedback.md#english)

## v0.34.0

- 「增强人脸识别」现支持「宽区域 AF（L－人物）」和主体识别设为「人物」的 C1／C2。人头和眼睛补检受当前对焦框限制，移动或调整对焦框后会丢弃旧结果。 [增强人脸识别](docs/enhanced-face-detection.md)
- **Enhanced face detection** now supports **Wide-area AF (L-people)** and C1/C2 with **Subject detection** set to **People**. Supplemental head and eye candidates are limited to the active focus area. Moving or resizing the area discards results from the previous area. [Enhanced face detection](docs/enhanced-face-detection.md#english)
- 新增「屏幕截图」。在 f2 自定义控制中分配按键，单按可保存菜单、实时取景或回放信息。在设定菜单可选择 JPEG、BMP，或同时保存两种格式。默认仅保存 JPEG。JPEG 使用原厂照片编号，可在机内回放和放大。 [屏幕截图](docs/screen-capture.md)
- Added **Screen capture**. Assign a button in f2 Custom controls and press it once to save a menu, live view, or playback information. Choose JPEG, BMP, or both in the Setup Menu. JPEG is selected by default, uses the camera’s photo numbering, and supports in-camera playback and zoom. [Screen capture](docs/screen-capture.md#english)
- 新增「星光视图」，可在照片拍摄菜单开启，在暗光下提亮照片实时取景的暗部。 [星光视图](docs/starlight-view.md)
- Added **Starlight view** in the Photo Shooting Menu to lift shadows in low-light photo live view. [Starlight view](docs/starlight-view.md#english)
- 赞美 [tylermcm](https://github.com/tylermcm) 贡献「屏幕截图」和「星光视图」。 [PR #13](https://github.com/JKWTCN/z7ii-extensions/pull/13) · [PR #12](https://github.com/JKWTCN/z7ii-extensions/pull/12)
- Thanks to [tylermcm](https://github.com/tylermcm) for contributing Screen capture and Starlight view. [PR #13](https://github.com/JKWTCN/z7ii-extensions/pull/13) · [PR #12](https://github.com/JKWTCN/z7ii-extensions/pull/12)

## v0.33.2

- 修复 FX 4K 视频慢门再次开录时快门可能回到 1/30 秒、片头先暗后亮的问题。开录时沿用取景时选定的慢门曝光。[视频慢门](docs/movie-slow-shutter.md#v0332)
- 缩短片头第一张画面的停留时间，改善 MP4／AAC 封装兼容性。若遇到异常，请在停录后、下次开录前[导出日志](docs/firmware-version.md#导出日志--export-log)。
- 修复从 FAT32 SD 卡加载模块后无法保存设置或导出日志的问题。已在 Z 7II 上通过实机复测。FAT32 使用 `Z72EXT/`，exFAT 仍使用 `EXTENSIONS/`。[配置目录与迁移](docs/quick-start.md#配置目录)
- 修复照片后屏自定义 DISP 开启水平仪时，切换到「静音拍摄」后静音图标消失的问题。静音图标跟随当前预设的「其他信息」开关。 [自定义 DISP 页面](docs/custom-disp.md#v0332)
- 新增照片拍摄菜单「增强人脸识别」。首次使用为 ON。支持在人像自动区域 AF 中补充人头和眼睛候选，可在菜单关闭。[增强人脸识别](docs/enhanced-face-detection.md)
- FX 4K recording now keeps the slow shutter speed selected in live view. This fixes a return to 1/30 s on subsequent takes and a dark start followed by a jump in brightness. [Movie slow shutter](docs/movie-slow-shutter.md#v0332)
- Reduced the initial frame hold and improved MP4/AAC compatibility. If a problem occurs, [export the log](docs/firmware-version.md#导出日志--export-log) after stopping and before the next take.
- Fixed an issue that prevented the camera from saving settings or exporting logs when it loaded the module from a FAT32 SD card. Verified on a Z 7II. FAT32 cards now use `Z72EXT/`. The exFAT folder remains `EXTENSIONS/`. [Settings and migration](docs/quick-start.md#settings-folder)
- Fixed a missing Silent photography icon on custom photo DISP pages when the virtual horizon was enabled. The icon follows the current preset’s Other information setting. [Custom DISP pages](docs/custom-disp.md#v0332)
- Added **Enhanced face detection** to the Photo Shooting Menu. It starts ON on first use and can supplement head and eye candidates in Auto-area AF (people).  [Enhanced face detection](docs/enhanced-face-detection.md#english)

## v0.33.1

- 修复 C1/C2 放大区域框换色时，取景画面可能出现彩线的问题。已通过 Z 7 II 实机验证。「导出日志」保留了区域框诊断信息。[自定义宽区域 AF](docs/custom-wide-area-af.md#v0331) · [导出日志](docs/firmware-version.md#导出日志--export-log)
- 修复进入实时取景后，照片 f2 自定义控制可能导致「视频慢门 (M)」无法切换到 ON 的问题。[视频慢门](docs/movie-slow-shutter.md#v0331)
- 修复波形图与 Open Gate 的冲突。现在可以按任意顺序启用两者，同时保留 Open Gate 录像时的编码元数据重读功能。[曝光图表](docs/histogram-horizon.md#v0331) · [Open Gate 视频](docs/movie-open-gate.md#v0331)
- 修复照片后屏息屏唤醒后自定义 DISP 可能回到第一页的问题。已在 Z 7 II 上确认唤醒后仍显示极简页。[自定义 DISP 页面](docs/custom-disp.md#v0331)
- 主核组合模块构建时自动检查 Inline Hook 冲突，发现入口或跳板重叠、直接读取被改写的指令等问题时报告地址和源码位置并停止构建。[构建检查](docs/inline-hook-checks.md)
- Fixed colored lines that could appear in live view when an enlarged C1/C2 focus-area box changed color. Verified on a Z 7 II. **Export log** includes diagnostics for the focus-area box. [Custom wide-area AF](docs/custom-wide-area-af.md#english) · [Export log](docs/firmware-version.md#导出日志--export-log)
- Fixed an issue where photo f2 Custom controls could prevent **Extended shutter speeds (mode M)** from switching on after entering live view. [Movie slow shutter](docs/movie-slow-shutter.md#v0331)
- Fixed a conflict between Waveform and Open Gate. Either can now be enabled first, and Open Gate can still retry reads of invalid encoder metadata during recording. [Exposure graph](docs/histogram-horizon.md#v0331) · [Open Gate](docs/movie-open-gate.md#v0331)
- Fixed an issue that could reset Custom DISP to the first page when the rear monitor woke up in photo mode. Verified on a Z 7 II with the Minimal page selected. [Custom DISP pages](docs/custom-disp.md#v0331)
- Main module builds now check for inline hook conflicts. Overlapping sites or branch islands and direct reads of patched instructions stop the build with the affected addresses and source locations. [Build checks](docs/inline-hook-checks.md#english)

## v0.33.0

- 修正 Type A 水平仪的俯仰方向。向下压镜头时中央短线上移，向上抬镜头时短线下移。 [水平仪样式](docs/virtual-horizon.md)
- 新增照片 AF-C 合焦反馈。合焦时对焦框变绿，开启蜂鸣音时播放一次原厂提示音。已通过 Z 7 II 实机验收。 [使用说明与实机照片](docs/afc-focus-feedback.md)
- 修复 C1/C2 放大对焦区域后，取景中可能不显示区域框和主体框的问题。已在 Z 7 II 实机复验。 [自定义宽区域 AF](docs/custom-wide-area-af.md)
- 优化双 E6 鸟类 AF 的取帧和派工。副 E6 推理期间，主 E6 可以预先保留下一帧。搜索和重捕获的最短采样间隔为 32 ms。 [鸟类 AF 实机对照](docs/bird-af.md#v0330)
- 新增「曝光图表」。照片取景、视频待机和录制时可在直方图和亮度波形图之间选择，已通过 Z 7 II 实机验收。 [使用说明与实机照片](docs/histogram-horizon.md)
- 照片 f2 新增播放、释放模式和删除键的自定义分配。Fn1／Fn2 原厂选项直接按「按下」和「按住转拨盘」分组，保存后返回总览，机身图随焦点高亮。已通过 Z 7 II 实机验收。 [使用说明与实机照片](docs/f2-custom-controls.md)
- 修复 Open Gate 录制时下方的横向色带及 H.264 输出异常引起的停录。保留 FX 3:2 读出，成片为 2058 × 1372、25p，去除右侧和底部补边。另修复慢动作档位的原厂菜单事件表结束标记遗漏问题。 [Open Gate 视频](docs/movie-open-gate.md)
- 修复录制中短暂的传感器时序偏差可能导致视频慢门退出的问题。「导出日志」增加慢门退出原因、时序重试和设置恢复状态。 [视频慢门](docs/movie-slow-shutter.md#v0330)
- 修复 FX 4K 慢门 MP4 长录后视频轨可能被压短的问题。FX 4K 30p、1/4 秒实机录满 29:59，成片音视频轨等长。 [视频慢门](docs/movie-slow-shutter.md#v0330)
- Corrected the Type A virtual horizon pitch direction. The center marks move up when the lens tilts down and down when it tilts up. [Virtual horizon style](docs/virtual-horizon.md#english)
- Added focus confirmation in photo AF-C. The focus box turns green, and the camera plays its focus-confirmation tone when the beep is enabled. Verified on a Z 7 II. [Instructions and on-camera photo](docs/afc-focus-feedback.md#english)
- Fixed an issue where the focus-area and subject boxes could disappear in live view when enlarging the C1/C2 focus area. Verified on a Z 7 II. [Custom wide-area AF](docs/custom-wide-area-af.md#english)
- Improved capture and dispatch for dual EXPEED 6 Bird AF. The main processor can queue the next frame while the second processor runs inference. The minimum capture interval during search and reacquisition is 32 ms. [Bird AF on-camera comparison](docs/bird-af.md#v0330)
- Added Exposure graph. Choose a histogram or luma waveform for photo live view, movie standby, and recording. Verified on a Z 7 II. [Instructions and on-camera photo](docs/histogram-horizon.md)
- Added the playback, release mode, and delete buttons to photo f2 Custom controls. Stock Fn1/Fn2 assignments appear in the Press and Hold + turn command dials groups. Saving returns to the overview, where the camera diagram highlights the selected button. Verified on a Z 7 II. [Instructions and on-camera photos](docs/f2-custom-controls.md#english)
- Fixed Open Gate horizontal banding during recording and a stop caused by invalid H.264 output metadata. FX 3:2 readout is retained, with padding removed from the right and bottom of the 2058 × 1372, 25p output. Also fixed missing menu event terminators for slow-motion presets. [Open Gate video](docs/movie-open-gate.md#english)
- Fixed an issue where a brief sensor timing mismatch could disengage slow shutter during recording. **Export log** now reports the reason, timing retries, and settings restoration status. [Movie slow shutter](docs/movie-slow-shutter.md#v0330)
- Fixed shortened video playback after a long FX 4K slow-shutter MP4 recording. An on-camera test at FX 4K 30p and 1/4 s reached the 29:59 recording limit and produced matching audio and video track durations. [Movie slow shutter](docs/movie-slow-shutter.md#v0330)

## v0.32.0

- 发布 `1.70-r5` 宿主,增加对另外一颗 e6 的控制.
- 鸟类 AF 结合鸟身置信度和位置筛选鸟头候选，减少背景误框和锁偏。已通过离线回放验证。 [鸟类 AF](docs/bird-af.md)
- 鸟类 AF 可在 `1.70-r5` 上使用副 E6 进行鸟身和头眼检测。CFexpress 实机对照中，平均单次推理从 110.2 ms 降至 35.9 ms。 [双 E6 鸟类 AF](docs/bird-af.md#v0320-双-expeed-6--dual-expeed-6)
- 鸟类 AF 训练集增加火烈鸟,家朱雀,环嘴鸥,美洲金翅雀.
- 飞机和车辆识别与鸟类共用一份 `Z72SLV.BIN`，按当前 AF 模式在副 E6 上推理。三个模型的主副侧同帧输出一致。车辆已通过 CFexpress 实机验证，飞机的副侧推理已通过离线回放。 [飞机 AF](docs/aircraft-af.md) · [车辆 AF](docs/vehicle-af.md)
- 修复 C1/C2 对焦区域设为 40×40 时取景出现色线的问题。已在 Z 7 II 上验证，半按和松开快门时均无色线。 [自定义宽区域 AF](docs/custom-wide-area-af.md)
- 修复竖拍时照片 i 菜单的 AF 区域选择页无法左右移动的问题。两种竖持姿势下的左右选择和 OK 确认均已通过实机验证。 [后屏竖拍界面](docs/portrait-ui.md#v0320)
- 设定菜单新增「水平仪样式」，可选中央双轴 Type A、边缘标尺 Type B 或原厂 Type C，右侧显示当前字母。三种样式均已通过 Z 7 II 实机验收。 [使用说明与实机照片](docs/virtual-horizon.md)
- 修复 FX 4K 慢门 MP4 因 AAC 批次裁剪而提前中断的问题。FX 4K 30p、1/4 秒实机连续录制 10 分 23 秒，音画齐尾。符合条件的录像卡按实际写入量判断容量停录，单段上限仍为 29:59。 [视频慢门](docs/movie-slow-shutter.md)
- Released host firmware `1.70-r5`, adding support for controlling the second EXPEED 6 processor.
- Bird AF uses body confidence and position to screen head candidates, reducing background detections and misplaced locks in offline replay. [Bird AF](docs/bird-af.md#english)
- Bird AF can use the second EXPEED 6 on `1.70-r5` for bird-body detection and head localization. In a CFexpress on-camera comparison, average inference time fell from 110.2 ms to 35.9 ms. [Dual EXPEED 6 Bird AF](docs/bird-af.md#v0320-双-expeed-6--dual-expeed-6)
- Added flamingos, House Finches, Ring-billed Gulls, and American Goldfinches to the Bird AF training set.
- Aircraft and Vehicle AF share one `Z72SLV.BIN` with Bird AF. The second EXPEED 6 runs the model for the selected AF mode. All three models matched their main-processor outputs on the same frames. Vehicle offload was verified on-camera with CFexpress, and aircraft offload was verified in offline replay. [Aircraft AF](docs/aircraft-af.md#english) · [Vehicle AF](docs/vehicle-af.md#english)
- Fixed colored lines in live view when the C1/C2 focus area is set to 40 × 40. On a Z 7 II, no colored lines appeared when half-pressing or releasing the shutter button. [Custom wide-area AF](docs/custom-wide-area-af.md#english)
- Fixed left/right navigation in the portrait photo i-menu AF-area picker. Selection and OK confirmation were verified on a Z 7II in both portrait orientations. [Portrait display](docs/portrait-ui.md#v0320)
- Added **Virtual horizon style** to the Setup Menu with a central Type A display, edge scales in Type B, and the Z 7II display in Type C. The active letter appears on the right. All three styles were verified on a Z 7II. [Guide and on-camera photos](docs/virtual-horizon.md#english)
- Fixed premature stops when an AAC batch exceeded the audio allowance in FX 4K slow-shutter MP4 recording. An on-camera test at FX 4K 30p and 1/4 s recorded for 10 minutes 23 seconds with matching audio and video durations. Eligible cards use bytes written to determine when to stop for capacity. The 29:59 clip limit still applies. [Movie slow shutter](docs/movie-slow-shutter.md#english)

## v0.31.0

- 修复从照片切到视频后，按 DISP 切页可能导致相机卡死的问题。已通过 Z 7II 实机验证。 [自定义 DISP 页面](docs/custom-disp.md)
- 修复 Open Gate 进出 i 菜单或主菜单时退回 1080/25 的问题。将电子减震由开启切到关闭后，仍可录制 2070×1380、25p。已通过 Z 7II 实机验证。 [Open Gate 视频](docs/movie-open-gate.md)
- 视频拍摄菜单新增「提升视频码率」，支持八个原厂高画质规格。1080p60 运动样片从 50.11 提升至 62.45 Mbps，增幅 24.6%。 [提升视频码率](docs/movie-bitrate.md)
- 新增 USB 外接识别。ZBridge 在 Android 手机上本地识鸟，相机执行对焦。照片 AF-S／AF-C 支持宽区域、自动区域、C1／C2 和 f2 快捷切换，USB 图标和识别已通过 Z 7II 实机验证。 [USB 外接识别与下载](docs/usb-external-af.md)
- 补齐照片模式下 f2「设定优化校准」的风味灵活颜色 B 槽。按住指定按钮转动拨盘即可选择配方，与照片 i 菜单共用选择。已通过 Z 7II 实机验证。 [风味灵活颜色](docs/flexible-color.md)
- Fixed a camera freeze that could occur when pressing DISP after switching from photo to movie mode. Verified on a Z 7II. [Custom DISP pages](docs/custom-disp.md)
- Fixed Open Gate falling back to 1080/25 when opening or leaving the i menu or main menu. Turning off Electronic VR preserves 2070 × 1380 at 25p recording. Verified on a Z 7II. [Open Gate video](docs/movie-open-gate.md#english)
- Added **Increase video bitrate** to the Movie Shooting Menu for eight stock high-quality modes. On-camera 1080p60 motion clips averaged 50.11 Mbps with OFF and 62.45 Mbps with ON, a 24.6% increase. [Increase video bitrate](docs/movie-bitrate.md#english)
- Added USB external recognition. ZBridge detects birds on Android and the camera handles autofocus. Photo AF-S and AF-C support wide-area, auto-area, C1/C2, and f2 shortcuts. The USB icons and recognition were verified on a Z 7II. [USB external recognition and download](docs/usb-external-af.md#english)
- Flexible Color B slots are now available through the photo f2 **Set Picture Control** shortcut. Hold the assigned button and rotate a command dial to select a preset. The shortcut and photo i menu share the selection. Verified on a Z 7II. [Flexible Color](docs/flexible-color.md#english)

## v0.30.0

- 组合模块迁移到重构后的功能框架。各功能设置保存在实际加载 `Z72APP.BIN` 的卡的 `EXTENSIONS/` 目录。从旧版升级后，原先只保存在 `Z72APP.CFG` 的选项需重新设置。可保留旧文件用于回退。 [升级说明](docs/quick-start.md#复制模块)
- 照片拍摄功能集中在「照片拍摄菜单」底部、原厂「静音拍摄」之后。电量百分比显示和焦距显示在设定菜单中分别提供独立开关。 [菜单入口](docs/quick-start.md#菜单入口)
- 照片 AF-S／AF-C 新增飞机和车辆识别，均支持自动区域、宽区域、C1／C2 和 f2 快捷切换。鸟类 AF 改为整帧粗检加鸟头定位的两级模型。 [飞机 AF](docs/aircraft-af.md) · [车辆 AF](docs/vehicle-af.md) · [鸟类 AF](docs/bird-af.md)
- 照片取景新增像素变化拍摄、预拍摄和陷阱对焦的状态图标。 [实机画面](docs/photo-capture-status.md)
- 修复 i 菜单和拨轮选择 Open Gate 时的确认和刷新，以及与风味灵活颜色共用回调的问题。改进视频慢门的开录与录制切换，降低 FX 1080p 25p 一秒慢门录像的画面延迟。 [Open Gate 视频](docs/movie-open-gate.md) · [视频慢门](docs/movie-slow-shutter.md)
- 修复 FX 4K 慢门 MP4 停录时丢失尾帧、视频轨过早结束的问题。FX 4K 30p、一秒快门和 AAC 音频实机录制 6 分 43 秒，音画齐尾。 [视频慢门](docs/movie-slow-shutter.md)
- 扩大的宽区域 AF 以轮廓显示。像素变化拍摄在机身支持时临时启用防抖，自动标定支持 RAW／JPEG 分卡。 [自定义宽区域 AF](docs/custom-wide-area-af.md) · [位移标定](docs/IBIS-calibration.md)
- 设定菜单新增「导出日志」，在加载卡保存编号日志，包含启动和录像诊断。 [导出日志](docs/firmware-version.md#导出日志--export-log)
- The combined module now uses the refactored feature framework. Each feature stores its settings under `EXTENSIONS/` on the card that loaded `Z72APP.BIN`. After updating, reapply settings that existed only in `Z72APP.CFG`. Keep the old file for rollback. [Quick Start](docs/quick-start.md#copy-the-module)
- Photo shooting extensions appear at the bottom of the Photo Shooting Menu, after **Silent photography**. Battery percentage display and Focal length display have their own entries in the Setup Menu. [Menu locations](docs/quick-start.md#menu-locations)
- Photo AF-S and AF-C add aircraft and vehicle detection in auto-area, wide-area, and C1/C2 modes, with f2 shortcuts. Bird AF now uses a full-frame search followed by bird-head localization. [Aircraft AF](docs/aircraft-af.md#english) · [Vehicle AF](docs/vehicle-af.md#english) · [Bird AF](docs/bird-af.md#english)
- Photo live view shows status icons for pixel shift, pre-capture, and trap focus. [On-camera examples](docs/photo-capture-status.md)
- Fixed Open Gate confirmation and refresh in the i menu and command-dial picker, including a callback conflict with Flexible Color. Improved slow-shutter recording transitions and reduced image latency at one second in FX 1080p at 25p. [Open Gate](docs/movie-open-gate.md#english) · [Movie slow shutter](docs/movie-slow-shutter.md#english)
- Fixed dropped tail frames and shortened video playback after stopping FX 4K slow-shutter MP4 recording. An on-camera test at FX 4K 30p with a one-second shutter and AAC audio produced matching video and audio durations of 6 minutes 43 seconds. [Movie slow shutter](docs/movie-slow-shutter.md#english)
- Enlarged wide-area AF frames use outlines. Pixel shift temporarily enables vibration reduction where supported, and automatic calibration supports RAW and JPEG routed to separate cards. [Custom wide-area AF](docs/custom-wide-area-af.md#english) · [Calibration](docs/IBIS-calibration.md#why-calibrate)
- **Export log** in the Setup Menu saves numbered startup and movie diagnostics to the module card. [Export log](docs/firmware-version.md#导出日志--export-log)

## v0.29.0

- 新增 Open Gate 视频。在 FX 视频模式下机内录制 2070×1380、25p、3:2 视频。可从原厂「画面尺寸／帧频」菜单选择 **OG 25**。目前 i 菜单和波轮选择有 bug。 [Open Gate 视频](docs/movie-open-gate.md)
- 鸟类 AF 改用单级鸟头识别。取景时跟随已识别的鸟头，跟丢后重新搜索。支持照片 AF-S／AF-C 和 AF-ON。[鸟类 AF](docs/bird-af.md)
- 修复视频慢门在开录时延迟生效的问题。慢门曝光可在取景中预览，录制时可用主指令拨盘换档。改进开录、停录和关机时的计时交接。[视频慢门](docs/movie-slow-shutter.md)
- 构图辅助新增「开机自动开启」，默认 OFF。开启后每次开机进入照片后屏取景时自动显示所选参考图，无需绑定快捷键，仍可手动隐藏。设置独立保存在 `EXTENSIONS/REFBOOT.CFG`。[构图辅助](docs/composition-reference.md)
- 构图辅助不透明度由五档细化为十二档：10%～100%、每 10% 一档，另保留 25% 和 75%。旧配置保持原效果，PNG 透明区域继续保留。两项功能均已通过实机验证。
- 修复 Parsek NEFX 读取 TIFF 目录位于 RAW 数据之后的 Z7 II 原片时报错的问题。[Parsek NEFX](tools/parsek_nefx/README.md)
- Added Open Gate for in-camera 2070×1380, 25p, 3:2 recording in FX movie mode. Select **OG 25** from the stock Frame size/frame rate menu. Selection through the i menu or command dial has known issues. [Open Gate video](docs/movie-open-gate.md#english)
- Fixed delayed slow-shutter activation at the start of movie recording. Live view previews slow shutter, and the main command dial can change shutter speed during recording. Improved timing handoffs at start, stop, and shutdown. [Movie slow shutter](docs/movie-slow-shutter.md#english)
- Added **Enable at startup** to Composition reference, defaulting to OFF. When enabled, the selected reference appears automatically in photo rear-screen live view on each startup, without assigning a shortcut. It can still be hidden manually. The switch is saved separately in `EXTENSIONS/REFBOOT.CFG`. [Composition reference](docs/composition-reference.md#english)
- Expanded reference opacity from five to twelve levels: 10% to 100% in 10% steps, plus 25% and 75%. Existing settings retain their original effect, and PNG transparency is preserved. Both features passed on-camera testing.
- Bird AF uses a single-stage bird-head detector and follows the detected head in live view. It resumes the search when the target is lost. Supports photo AF-S/AF-C and AF-ON. [Bird AF](docs/bird-af.md#english)
- Fixed a Parsek NEFX error when reading Z7 II files whose TIFF directories follow the RAW image data. [Parsek NEFX](tools/parsek_nefx/README.md)

## v0.28.1

- 鸟类 AF 增加了更多鸟类的识别，增加支持照片 AF-S，可在待机取景时显示识别框，并通过 AF-ON 单次对焦。适用于「自动区域 AF（鸟）」「宽区域 AF（鸟）」及启用鸟类识别的 C1／C2。[鸟类 AF](docs/bird-af.md)
- 修复开机时九宫格恢复慢的问题。模块读取设置后立即应用保存的网格样式，并在显示空闲时补刷已画出的网格。
- 修复照片竖拍时即时取景预览指示遮挡快门速度的问题。
- 修复自定义 DISP 隐藏剩余可拍摄张数后仍显示空括号的问题。极简页和构图页的隐藏效果，以及切回标准页后的恢复。
- 预拍摄与「旋转至倒置方向」的开关状态在确认后立即更新。像素变化拍摄单组结束后自动显示关闭，浏览器相册在菜单停留期间自动刷新服务状态。
- Bird AF now recognizes more bird species and supports AF-S in photo mode. Detection boxes appear in live view, and pressing AF-ON focuses once. This applies to **Auto-area AF (birds)**, **Wide-area AF (birds)**, and C1/C2 presets set to Birds. [Bird AF](docs/bird-af.md#english)
- Fixed delayed restoration of the 3×3 framing grid at startup. The module applies the saved style as soon as settings are read and refreshes the grid already on screen when the display is idle.
- Fixed the live view preview indicator overlapping the shutter speed in portrait photo mode.
- Fixed empty brackets after Custom DISP hides the remaining shot count. On-camera testing confirmed that the count and its brackets disappear on the **Minimal** and **Composition** pages and reappear when switching back to **Standard**.
- Pre-capture and Rotate inverted show the new switch state as soon as a choice is confirmed. Pixel shift shows Off when a single set ends, and Browser gallery refreshes its service status while the menu is open.

## v0.28.0

- `1.70-r4` 宿主支持从 SD 或 CFexpress Type B 加载模块，双卡均已就绪且有模块时优先 SD。宿主支持最大 4 MiB 模块文件和 12 MiB 镜像与 BSS。
- `Z72APP.CFG` 和配套文件跟随实际加载模块的卡，继续兼容已有正式配置。「自定义固件版本」显示宿主版本和 `BIN: SD` 或 `BIN: CFB`。加载及设置卡切换已通过实机验证。
- 照片 AF-C 新增「宽区域 AF（鸟）」和「自动区域 AF（鸟）」，支持取景时显示识别框、AF-ON 对焦及 f2 AF 区域快捷键。自定义宽区域 C1／C2 可选择鸟类识别并独立调整对焦区域大小。鸟类专属设置保存在 `EXTENSIONS/BIRD.CFG`。[鸟类 AF](docs/bird-af.md)
- Host `1.70-r4` loads modules from SD or CFexpress Type B, with SD taking priority when both cards are ready and have a module. The host supports module files up to 4 MiB and image plus BSS up to 12 MiB.
- `Z72APP.CFG` and companion files follow the loaded module’s card, using the existing configuration format. **Custom firmware version** shows the host revision and `BIN: SD` or `BIN: CFB`. Module loading and settings card selection passed on-camera testing.
- Photo AF-C adds **Wide-area AF (birds)** and **Auto-area AF (birds)**, with live-view detection boxes, AF-ON focusing, and f2 AF-area shortcuts. The resizable C1/C2 presets also support bird detection. Bird-specific settings are stored in `EXTENSIONS/BIRD.CFG`. [Bird AF](docs/bird-af.md#english)

## v0.27.0

- 视频拍摄菜单新增「扩展快门速度范围(M 模式)」。支持 FX 1080p 24p／25p 和 FX 4K 24p／25p／30p，最长 1 秒。
- Added **Extended shutter speeds (mode M)** to the Movie shooting menu. Supported FX modes are 1080p at 24p or 25p and 4K at 24p, 25p, or 30p, with exposures up to one second.

## v0.26.1

- 照片后屏的自定义 DISP 网格在眼感切换完成、渲染器空闲后刷新，减少网格更新对取景和后屏／取景器切换的影响。
- 修复像素变化拍摄的负数位移指令编码，改善 32 张自动标定的 RAW 配准和逐帧补测。
- 修复机身「视频文件类型」设为 MP4 时，单录 RAW 视频未保存音频、导出 CinemaDNG 时缺少 WAV 的问题。
- Custom DISP refreshes the photo rear-LCD grid once the eye-sensor display switch is complete and the renderer is idle, reducing interference with live view and LCD/EVF switching.
- Corrected signed pixel-shift commands and improved RAW registration and per-frame fallback for 32-shot calibration.
- Fixed missing WAV exports from ZRV-only recordings when the camera's Movie file type is set to MP4.

## v0.26.0

- 新增陷阱对焦，使用原厂合焦结果自动释放快门。支持半按快门、AF-ON、任一按钮或持续检测，以及每次拍摄 1／2／3／4／5／10／20 张。
- 陷阱对焦的开关、启动方式和张数随 SD 模块设置保存，初始为 OFF。
- 照片后屏的自定义 DISP 支持各预设独立选择取景网格，右栏显示当前样式。修复开启水平仪后快门类型、白平衡和防抖图标缺失的问题。
- Added trap focus, which releases the shutter when the camera confirms focus. Choose shutter half-press, AF-ON, either button, or continuous detection, with 1, 2, 3, 4, 5, 10, or 20 shots per trigger.
- The trap focus switch, start mode, and shot count are saved with the SD module settings. Trap focus defaults to off.
- Photo rear-LCD Custom DISP presets can select independent framing-grid styles. The grid row shows the current selection. Restored shutter type, white balance, and vibration reduction icons when the virtual horizon is enabled.

## v0.1.0-preview.54

- 机内合成新增全尺寸 JPEG 和 16 位线性 DNG。16 张实机测试耗时约为 JPEG 4 分钟、DNG 8 分钟。
- 合成进度页新增「请不要退出此界面」提示。
- 恢复自定义水平仪页上焦距左侧的防抖图标。
- 预拍摄新增 RAW＋JPEG 类型，首次默认 JPEG。类型、时长及启动方式保存到 SD 模块设置。半按或 AF-ON 启动后，全按沿用同一次原厂 H+。
- 打开预拍摄时自动切换到静音拍摄和 H+，关闭后在连拍及写卡结束时恢复原设置。
- Added full-resolution JPEG and 16-bit linear DNG output to in-camera merge. A 16-shot camera test took about 4 minutes for JPEG and 8 minutes for DNG.
- Added a reminder to stay on the merge progress screen.
- Restored the vibration reduction icon beside the focal length on Custom DISP horizon pages.
- Added RAW+JPEG as a pre-capture type, with JPEG as the initial default. Type, duration and start control are saved in the SD module settings. Fully pressing the shutter continues the H+ burst started by half-press or AF-ON.
- Enabling pre-capture switches to silent photography and H+. Turning it off restores the previous settings after the burst and writes finish.

## v0.1.0-preview.53

- 加入 4／8／16／32 张机内自动位移标定，按档位保存并自动应用，逐轮导出实测偏差和 D7 指令。
- Added in-camera calibration for all four shot counts, with individual profiles applied automatically and per-round CSV logs for measured errors and D7 commands.
