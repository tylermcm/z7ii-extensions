# Battery percentage display / 电量百分比显示

Show the camera-reported battery percentage inside the battery outline on the rear LCD in photo mode and movie standby or recording. Small centered digits replace the charge bars, with a transparent background that lets the live image show through. The value comes from the same native snapshot as Battery info, rather than an estimate based on the number of bars.

照片模式及视频待机、录制期间，后屏 LCD 均支持在电池框内显示机身报告的真实电量百分比。数字以小字号居中，替换原厂电量填充条，背景透明，可透出取景画面。读数来自原厂「电池信息」使用的同一电量快照，不按图标格数估算。

- **Setup Menu → Battery percentage display** is a global switch. It is **off by default**. The row shows ON/OFF and opens an Enable/Disable choice.
- The choice is independent of the four presets and the Custom pages master switch. It does not add a page to the DISP cycle. Turning it off restores the native battery icon.
- The percentage follows the native icon's visibility and the existing Auto rotate info layout. Native battery redraws, including focus-related redraws, refresh the percentage in the same pass. Old digits are cleared before painting; there is no solid background.
- Battery data is sampled once per second and refreshed when the grip slot indicator changes. With a battery grip attached, the rear LCD shows the percentage of the battery supplying power and keeps the native A or B label. If that slot has no valid reading, the camera shows the native battery icon.
- Photo and movie modes share the same global switch. Starting a recording keeps the percentage visible instead of restoring the native charge bars.
- The native information display, menus, playback, and viewfinder retain their existing battery presentation.

- 在「设定菜单 → 电量百分比显示」打开全局开关，**默认关闭**。右侧显示 ON／OFF，点开选择启用／禁用。
- 此项独立于四套预设和「自定义页面」总开关，不参与 DISP 页面循环；关闭后恢复原厂电量图标。
- 随原厂电池图标显示或隐藏，并支持现有「自动旋转信息显示」布局。对焦等操作触发原厂电池重绘时，百分比在同一轮绘制中刷新。先清除旧数字再重画，保持透明底。
- 平时每秒读取一次电量，手柄槽位标记改变时立即重读。安装电池手柄后，后屏显示当前供电槽的百分比，并保留原厂 A／B 标记。当前槽没有有效读数时显示原厂电池图标。
- 照片和视频共用同一全局开关；开始录制后仍保持百分比，不再恢复原厂电量填充条。
- 原厂参数信息页、菜单、回放及取景器保留各自的电量显示方式。

The setting is saved in `EXTENSIONS/BATTDEV.CFG` on the module card. Labels are available in English, Simplified Chinese, and Traditional Chinese; a small supplemental font supplies missing Chinese glyphs.

设置独立保存在加载卡的 `EXTENSIONS/BATTDEV.CFG`。菜单支持简体中文、繁体中文和英文，缺少的中文字形由模块的小型补充字库提供。

## Verification / 验证

### Battery grip / 手柄电量

**Hardware verified.** In the December 13, 2026 camera check ahead of v0.35.0, Battery info showed A at `89%` and B at `96%`, with A highlighted as the power source. Photo live view showed `89%` inside the battery outline next to the native `A` label.

**已实机验证。** 2026-12-13 的 v0.35.0 发布前实机复测中，原厂「电池信息」显示 A 槽 `89%`、B 槽 `96%`，并高亮当前供电的 A 槽。照片取景的电池框内显示 `89%`，框旁保留原厂 `A` 标记。

![Native Battery info showing A at 89% and B at 96% / 原厂电池信息显示 A 槽 89%、B 槽 96%](images/z7ii-battery-grip-info.jpg)

![Photo live view showing grip battery A at 89% / 照片取景显示手柄 A 槽 89%](images/z7ii-battery-grip-live-view.jpg)

### Movie recording / 视频录制

**Hardware verified.** On November 15, 2026, the user confirmed the 58,452-byte complete combined module keeps the percentage visible while recording. The supplied images show `90%` both in movie standby and during active recording, with the REC indicator, red recording border, and native audio meters visible.

**已实机验证。** 2026-11-15，用户确认 58,452 字节完整组合模块在录制期间也能保持百分比。提供的照片中，视频待机与实际录制时均显示 `90%`；录制画面同时显示 REC 标记、红色录制边框及原厂双声道电平条。

![Hardware-verified battery percentage during active movie recording / 已实机验证的录制中电量百分比](images/z7ii-battery-percentage-movie-recording.jpg)

![Hardware-verified battery percentage in movie standby / 已实机验证的视频待机电量百分比](images/z7ii-battery-percentage-movie-standby.jpg)

Local checks reproduce the earlier rejection of nonzero movie display states, then execute the native battery-visibility selector and test all four supported states, repeated redraws, and three orientations. Photo-mode exclusions, the global switch, and native-icon restoration remain covered.

本地检查先复现此前拒绝非零视频显示状态的问题，再执行原厂电池可见性选择，检查四种合法状态、反复重绘及三种方向。照片模式的排除规则、全局开关和原厂图标恢复也保持覆盖。

### Photo mode and menus / 照片模式与菜单

**Hardware verified.** On November 13, 2026, the user confirmed the 47,708-byte complete combined module passed camera testing. The menu photos show the earlier placement under **Custom DISP pages** with the OFF indicator. The live-view photo shows `82%` alongside the focal length, histogram, and virtual horizon.

**已实机验证。** 2026-11-13，用户确认 47,708 字节完整组合模块通过实机验证。菜单照片拍摄于开关仍位于「自定义DISP页面」的旧版，显示中英文标签及 OFF 状态。取景照片中，电量 `82%` 与焦距、直方图、水平仪同时显示。

![Hardware-verified Chinese global battery percentage setting / 已实机验证的中文电量百分比全局设置](images/z7ii-battery-percentage-menu-zh-cn.png)

![Hardware-verified English global battery percentage setting / 已实机验证的英文电量百分比全局设置](images/z7ii-battery-percentage-menu-en.png)

![Hardware-verified transparent battery percentage in photo live view / 已实机验证的照片取景透明底电量百分比](images/z7ii-battery-percentage-live-view.png)

Local checks cover default-off behavior, menu selection and cancellation, persistence and legacy configuration migration, independence from the DISP master, native icon restoration, transparent clearing, focus redraws, rotation geometry, and native glyph decoding.

本地检查覆盖默认关闭、菜单选择与取消、保存及旧配置迁移、独立于 DISP 总开关、恢复原厂图标、透明清除、对焦重绘、旋转位置及原厂字形解码。

## 版本更新 / Version history

### v0.35.0

- 修复安装电池手柄后，开启电量百分比却显示 0% 或原厂电量条的问题。后屏显示当前供电槽的百分比，保留原厂 A／B 标记。 [实机记录](#battery-grip--手柄电量)
- Fixed incorrect percentage display with a battery grip attached. The rear monitor shows the active battery's percentage beside the stock A or B label. [On-camera verification](#battery-grip--手柄电量)

### v0.1.0-preview.44

- 取景中调整 ISO 或曝光补偿时保留电量百分比。
- Keeps the battery percentage visible while adjusting ISO or exposure compensation in live view.

### v0.1.0-preview.42

- 修正旧电量数字的同步清除，并将竖拍电量文字的绘制限制在电池框区域。
- Synchronizes clearing of the old battery digits and confines portrait battery text positioning to the battery icon area.

### v0.1.0-preview.36

- 切换横竖取景时先清除原电量文字，修复旧文字的清除区域覆盖竖拍 ISO 控件的问题。
- Clears the previous battery text before the live-view layout rotates, preventing its old area from erasing the portrait ISO control.

### v0.1.0-preview.15

- 视频待机和录制使用原厂电池图标的可见性规则。开始录制后继续显示电量百分比。
- Applies the native battery visibility rules in movie standby and during recording, keeping the percentage visible after recording starts.

### v0.1.0-preview.10

- 首次加入全局「电量百分比显示」。后屏透明电池框可显示机身报告的真实电量。
- Added the global Battery percentage display setting, which shows the camera-reported percentage in the transparent battery icon on the rear screen.
- 关掉全局开关时停止采样电量，后屏恢复原厂电池图标。
- Turning off the global switch stops percentage sampling and restores the native battery icon on the rear screen.
