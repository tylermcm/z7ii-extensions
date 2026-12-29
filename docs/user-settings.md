# U1、U2、U3 扩展设置

从 v0.35.0 起，原厂「保存用户设定」也会把扩展设置保存到 U1、U2 或 U3。在普通档（例如 M）调好设置后，进入「设定菜单 → 保存用户设定」，选择目标 U 档并确认。拨到该 U 档时，相机会恢复该档的值。在 U 档内通过扩展菜单修改设置，也会保存到当前档。

| 菜单 | 随 U 档保存的设置 |
| --- | --- |
| 照片拍摄 | 像素变化拍摄、[非 CPU 镜头合焦辅助](non-cpu-focus-assist.md)、增强人脸识别、[主体识别 AF 防遮挡](subject-af-shield.md)、自定义宽区域 AF、独立鸟类／飞机／车辆／外接识别 AF、对象跟踪、星光视图、[自拍指示灯](self-timer-lamp.md)、[数码增距](digital-teleconverter.md) |
| 视频拍摄 | RAW 视频录制及其子项、视频慢门、提升视频码率、画面尺寸中的 Open Gate、[录制正计时](movie-record-countup.md) |
| 自定义设定 | 陷阱对焦、遮挡后找回主体、预拍摄、照片拍摄加亮显示、构图辅助、双击 ISO 快捷切换 |
| 设定 | 静音拍摄快门声音 |

每个功能单独保存一份 CFG，位置是实际加载 `Z72APP.BIN` 的卡上的 `EXTENSIONS/U1/`、`EXTENSIONS/U2/` 或 `EXTENSIONS/U3/`。FAT32 卡使用 `Z72EXT/`。普通档和全局选项使用顶层设置目录。缺少 CFG 的 U 档沿用普通档的功能设置及 C1／C2 的尺寸和主体定义，当前 AF 区域由机身保存的设定决定。选好扩展 AF 区域后，通过「保存用户设定」把扩展选项和对应的机身 AF 设置一起保存到所选档位。

从 v0.47.0 起，视频和照片的增强人脸与增强动物开关各自写入 U 档。独立鸟类、飞机、车辆、外接识别与主体跟踪的照片和视频选择分开保存。视频 C1／C2 的尺寸与主体由顶层目录的 MOVWIDE.CFG 管理。 [视频 AF 区域选择](photo-af-area.md#视频-af-区域模式)

原厂「设定菜单 → 重设用户设定」会清除所选档目录下的模块 CFG 和对应的临时文件与备份。其他 U 档和普通档的设置保留。

预拍摄和像素变化拍摄会在当前拍摄结束后恢复设置。RAW 内录、视频慢门和 Open Gate 会等待录制管线可切换。参考图、快门音 WAV 和像素变化拍摄的校准文件仍由各档共享。构图辅助的 f2 按键分配属于全局自定义控制。

用按键选择的[数码增距](digital-teleconverter.md)倍率不会改写任何 U 档的 CFG。它单独保存在顶层设置目录的 `TELELAST.CFG` 中，在待机唤醒或重新开机后恢复。将模式拨盘转到 U 档或从 U 档转出后，恢复该档位保存的倍率。

**实机验证。** 在 Z 7II 上确认预拍摄和 RAW 内录可以随 U 档切换，重设 U1 只清理 U1 的模块 CFG。

### 释放模式

**设定菜单 → 操作改进 → 释放模式自动确认**（默认关闭）。开启后，在照片 i 菜单或通过释放模式按钮打开五档选择界面，把黄色选框移到单张、L、H、H+ 或自拍即可应用，无需按 OK。可以继续移动选框，最后选中的档位生效。低速连拍速度和自拍延迟仍在「详情」里按原厂方式设定。

开关单独保存在模块卡的 `EXTENSIONS/RELAUTO.CFG`（FAT32 为 `Z72EXT/RELAUTO.CFG`），各模式共用。

**AUTO、P、S、A、M** 共用一份释放模式设置。在照片 i 菜单或用释放模式按钮选择单张、低速连拍 L、高速连拍 H、高速连拍（延长）或自拍，返回取景后，模块会在拍摄空闲时自动保存。比如选择 2 秒自拍，下次用同一张模块卡开机仍为 2 秒自拍。改回单张后，下次开机就是单张。

普通档的 `RELEASE.CFG` 位于模块卡的顶层设置目录，自拍时同时保存 2、5、10 或 20 秒延迟。拍摄张数和间隔仍由机身的 c2 控制。升级后首次在普通档开机时，模块沿用机身当前值，避免误用旧版仅供退出 U 档时恢复的记录。

**U1、U2、U3** 各自使用独立的 `RELEASE.CFG`，例如 `EXTENSIONS/U2/RELEASE.CFG`。通过「设定菜单 → 保存用户设定」确认后才会更新该档的释放模式。没有记录的 U 档沿用机身当前值，U 档的自拍延迟由机身 c2 决定。U 档之间切换不会改写普通档记录，返回普通档时恢复此前的选择。

## English

Starting with v0.35.0, **Setup Menu → Save user settings** also saves extension settings to U1, U2, or U3. Set up the camera in a regular mode such as M, choose a U slot, and confirm. Turning the dial to that slot restores its settings. Changing a setting through an extension menu while in a U mode saves it to that slot.

| Menu | Settings that follow U modes |
| --- | --- |
| Photo Shooting | Pixel shift shooting, [Non-CPU lens focus assist](non-cpu-focus-assist.md#english), enhanced face detection, [Subject AF occlusion guard](subject-af-shield.md#english), custom wide-area AF, standalone bird, aircraft, vehicle and external recognition AF, subject tracking, Starlight view, [Self-timer lamp](self-timer-lamp.md#english), and [Digital teleconverter](digital-teleconverter.md#english) |
| Movie Shooting | RAW video recording and its options, movie slow shutter, increased video bitrate, Open Gate under frame size, and [Recording count-up timer](movie-record-countup.md#english) |
| Custom Settings | Trap focus, reacquire after occlusion, pre-capture, photo highlight display, composition reference, and double-press ISO shortcut |
| Setup | Silent shutter sound |

Each extension has a separate CFG under `EXTENSIONS/U1/`, `EXTENSIONS/U2/`, or `EXTENSIONS/U3/` on the card that loaded `Z72APP.BIN`. FAT32 cards use `Z72EXT/`. Regular modes and global options use the top-level settings folder. A U mode with a missing CFG inherits the regular-mode settings, including C1 and C2 dimensions and subject definitions. The camera's saved AF-area mode controls which area is selected when the extension record is missing. After choosing an extended AF area, use **Save user settings** to store it together with its corresponding camera AF settings.

Starting with v0.47.0, U modes store separate photo and movie switches for face and animal enhancement. Standalone bird, aircraft, vehicle and USB areas and Subject tracking store separate photo and movie selections. Movie C1/C2 size and subject are stored in MOVWIDE.CFG in the top-level settings folder. [Movie AF areas](photo-af-area.md#movie-af-area-mode)

**Setup Menu → Reset user settings** clears the selected slot’s module CFGs and their temporary and backup files. The other U slots and regular-mode settings are preserved.

Pre-capture and pixel shift wait for the current capture to finish. RAW video, movie slow shutter, and Open Gate wait until the recording pipeline can switch. Reference images, shutter WAVs, and pixel-shift calibration files are shared across modes. The composition-reference f2 button assignment is a global custom control.

A [digital teleconverter](digital-teleconverter.md#english) factor chosen with a button never changes the CFG of a U slot. It is kept in `TELELAST.CFG` in the top-level settings folder and returns after standby or a restart. Turning the dial to or from a U mode restores the factor saved for that position.

**Hardware verified.** A Z 7II test confirmed that pre-capture and RAW video follow U modes, and resetting U1 clears only the U1 module settings.

### Release mode

**Setup Menu → Operation improvements → Auto apply release mode** is off by default. Turn it on to apply S, L, H, H extended or Self-timer as you move the highlight in the five-option selector. Open the selector from the photo i menu or with the release mode button. You can keep moving through the options without pressing OK. Use the native details screen to adjust continuous low speed or the self-timer delay.

All modes share `EXTENSIONS/RELAUTO.CFG` on the module card (`Z72EXT/RELAUTO.CFG` on FAT32).

**AUTO, P, S, A, and M** share one release mode. Choose Single frame, Continuous L, Continuous H, Continuous H (extended), or Self-timer from the photo **i menu** or with the release-mode button. Return to live view and the module saves the choice when shooting is idle. For example, choose the 2-second self-timer and it returns the next time you power on with the same module card. Choose Single frame again to start up in Single frame.

The top-level `RELEASE.CFG` on the module card includes the delay of 2, 5, 10, or 20 seconds when Self-timer is selected. The camera's c2 setting controls the shot count and interval. On the first regular startup after upgrading, the module keeps the camera's current mode because older records only tracked the last visit to a U slot.

**U1, U2, and U3** each have a separate file such as `EXTENSIONS/U2/RELEASE.CFG`. Confirm **Setup Menu → Save user settings** to update a slot's release mode. A slot without a record keeps the current camera setting. In U modes the camera's c2 setting supplies the delay. Switching between U slots preserves the regular selection, which returns when you leave U modes.

## 版本更新 / Version history

### v0.45.0

- 普通档开机时恢复上次选择的释放模式及自拍延迟。已在 Z 7 II 的 M 档验证，从高速连拍（延长）切到自拍后，关机再开机仍为自拍。手动改回单张或连拍后，下次开机使用新选择。 [PR #51](https://github.com/JKWTCN/z7ii-extensions/pull/51)
- Regular modes now recall the selected release mode and self-timer delay at startup. On a Z 7 II in M, Self-timer stayed selected after switching from Continuous H (extended) and restarting. Selecting single-frame or continuous shooting saves that choice for the next startup.
- [自拍指示灯](self-timer-lamp.md)可随 U1、U2、U3 分别保存。 [PR #50](https://github.com/JKWTCN/z7ii-extensions/pull/50)
- U1, U2 and U3 can each store a separate [Self-timer lamp](self-timer-lamp.md#english) setting.

### v0.39.0

- U1、U2、U3 现在可以分别保存和恢复[主体识别 AF 防遮挡](subject-af-shield.md)的开关状态。
- U1, U2 and U3 now save and recall the [Subject AF occlusion guard](subject-af-shield.md#english) setting independently.

### v0.38.0

- 修复从 U 档返回普通档时释放模式被覆盖的问题。例如，M 档设为单张，切到已保存高速连拍的 U3，再回到 M 档时会恢复单张。普通档之间切换沿用机身行为。已通过 Z 7 II 实机验证。
- Fixed release mode carrying over from a U slot to a regular mode. For example, if M uses single frame and U3 uses Continuous H, returning to M restores single frame. Switching between regular modes still follows the camera’s native behavior. Verified on a Z 7 II.

### v0.37.0

- 单张、连拍和自拍可随 U1、U2、U3 独立保存和恢复。 [释放模式](#释放模式)
- Single frame, continuous release, and self-timer can be saved and restored independently for U1, U2, and U3. [Release mode](#release-mode)

### v0.36.0

- 鸟类、飞机、车辆、外接识别的独立 AF 区域和对象跟踪可分别保存到 U1、U2、U3。切回照片后会恢复当前档的扩展 AF 选项。已通过 Z 7 II 实机验证。
- Standalone Bird, Aircraft, Vehicle, and USB recognition AF areas and Subject tracking can be saved separately to U1, U2, and U3. Returning to photo mode restores the current slot’s extension AF selection. Verified on a Z 7 II.

### v0.35.0

- 照片和视频拍摄菜单中的扩展设置可随 U1、U2、U3 保存和恢复，每个功能使用独立 CFG。
- Photo and movie shooting extension settings can be saved to and restored from U1, U2, and U3. Each extension uses a separate CFG.
