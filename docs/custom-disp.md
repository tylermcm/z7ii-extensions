# Custom DISP pages / 自定义 DISP 页面

In photo mode on the rear LCD, choose which pages participate in the DISP cycle and select each page's components. Disabled pages are skipped, and at least one page remains enabled. The Setup Menu entry **Custom DISP pages** follows the camera's language in English, Simplified Chinese, or Traditional Chinese.

照片模式的后屏 LCD 支持自定义 DISP 循环：选择参与循环的页面，并分别设置每页组件。禁用页面自动跳过，至少保留一页启用。设定菜单中的「自定义DISP页面」支持简体中文、繁体中文和英文。

Owner fork (2026-12-11): Custom Settings > d19 **Custom photo DISP pages** lists **Display 1-5** (Nikon's names), then Exposure graph and Focal length display. There is no master switch and no Reset preset row.

所有者分支（2026-12-11）：自定义设定 d19「自定义照片 DISP 页面」列出「显示 1」至「显示 5」（尼康名称），其后为曝光图表和焦距显示。没有总开关，也没有「恢复预设」。

| Page / 页面 | Default / 默认 |
| --- | --- |
| Display 1 / 显示 1 | The camera's own indicators-on screen / 原厂指示显示页 |
| Display 2 / 显示 2 | The camera's own simplified screen / 原厂简化显示页 |
| Display 3 / 显示 3 | The camera's own histogram screen / 原厂直方图页 |
| Display 4 / 显示 4 | The camera's own virtual horizon screen / 原厂水平仪页 |
| Display 5 / 显示 5 | The native information display, in the cycle / 原厂参数信息页，加入循环 |

A Display still at its default is drawn by the camera itself, so an untouched camera is the stock camera. The module takes over the DISP cycle only while some Display is changed or unchecked. Each of Display 1-4 has Page enabled, Shooting info (eight items), Framing grid, Histogram, Virtual horizon and Photo highlights. Nikon's **Custom Settings > Reset custom settings** returns every Display to its default. A record saved by earlier versions with Custom pages off loads as the defaults; one with Custom pages on keeps its four pages as Display 1-4.

保持默认的显示页由相机原厂绘制，未修改时与原厂相同。只有修改或取消某个显示页后，模块才接管 DISP 循环。显示 1-4 各有「页面启用」「拍摄信息」（八项）「取景网格」「直方图」「水平仪」「照片加亮」。尼康「自定义设定 → 重设自定义设定」会恢复所有显示页的默认值。

Presets with the virtual horizon enabled use the type selected under **Custom Settings → d14 Virtual horizon type**. [Virtual horizon type](virtual-horizon.md#english)

启用「水平仪」的预设使用「设定菜单 → 水平仪样式」中选择的样式。 [水平仪样式](virtual-horizon.md)

Use **Setup Menu → Battery percentage display** to control battery percentage for photo and movie live view. The global switch defaults to off and operates independently of the DISP presets. [Battery percentage display](battery-percent.md)

在「设定菜单 → 电量百分比显示」可统一控制照片和视频取景的电量显示。此全局开关默认关闭，独立于 DISP 预设。 [电量百分比显示](battery-percent.md)

The global battery percentage setting also applies to movie LCD standby and recording. Recording-time display was hardware verified on November 15, 2026; custom DISP page selection and components remain photo-LCD features.

全局电量百分比开关也适用于视频 LCD 的待机和录制，录制期间保持显示已于 2026-11-15 通过实机验证；自定义 DISP 页面选择及组件设置仍面向照片 LCD。

## Shooting information / 拍摄信息

**Shooting info** opens eight independent switches. Each preset saves its own selection; the parent row always shows `--` to indicate a submenu, while its child switches show ON/OFF. Minimal starts with the three exposure fields but can also display other groups when selected. Labels and status values use the native Setup Menu columns. Seven rows are visible at once, and the native scrollbar indicates the additional page containing the eighth option.

「拍摄信息」进入八项独立开关的子菜单，每套预设分别保存。上一级始终显示 `--`，提示该项有子菜单；子菜单各项显示 ON／OFF。极简页初始开启前三项，也可手动加入其他信息组。名称和状态采用原厂设定菜单的左右列布局，一次显示七行，右侧原厂滚动条提示第八项所在的下一页。

| Group / 信息组 | Display / 显示内容 |
| --- | --- |
| Shutter speed / 快门速度 | Shutter speed value / 快门速度 |
| Aperture / 光圈 | Aperture value / 光圈值 |
| ISO sensitivity / ISO感光度 | ISO and its automatic status / ISO 及自动状态 |
| Shooting mode / 拍摄模式 | P, A, S, M, and related modes / P、A、S、M 等模式 |
| Release mode / 释放模式 | Single-frame, continuous, and related release information / 单张、连拍等释放模式信息 |
| Focus information / 对焦信息 | Native focus-mode information / 原厂对焦模式信息 |
| Other information / 其他信息 | Shutter type, Silent photography icon, white balance, vibration reduction, remaining shot count, and other status widgets / 快门类型、静音拍摄图标、白平衡、防抖、剩余可拍摄张数及其余状态控件 |
| Focal length display / 焦距显示 | Live focal length reported by an electronic lens, when enabled under **Setup Menu → Focal length display** / 电子镜头报告的实时焦距，需开启「设定菜单 → 焦距显示」 |

In **Framing grid**, choose Off, Follow d12, 2×2, 3×3, 4×4, or Golden ratio for each preset. The right column shows the saved choice. Choosing a specific style displays a grid for that preset even when d12 is off. A grid enabled in an older configuration becomes Follow d12. Highlight pattern and threshold come from Photo shooting highlights.

每套预设的「取景网格」都可选择关闭、使用 D12、2×2、3×3、4×4 或黄金分割，右栏显示当前选择。选定具体样式后，即使全局 d12 关闭，该预设也会显示网格。旧配置的网格开启对应「使用 D12」。照片加亮图案及阈值取自「照片拍摄加亮显示」。

The AF frame layer, unidentified controls, and native warnings retain their original behavior.

对焦框层、未识别控件和原厂警告沿用原有规则。

Rear-LCD live-view presets follow Auto rotate info. The viewfinder, movie mode, physical MENU screens, playback, and magnified live view retain their existing display policies. Both LCD visibility-mask banks used before and during the observed focus operation follow the selected information groups; histogram placement temporarily extends the corresponding LCD masks and restores them afterward.

后屏取景预设遵循「自动旋转信息显示」。取景器、视频、实体 MENU、回放及放大取景沿用原有显示规则。普通取景和已观察到的对焦操作所用的两组 LCD 显示掩码都遵循信息组选项；直方图布局临时扩展对应掩码，完成后恢复。

The label **水平仪／水平儀** uses a small supplemental glyph set to avoid missing-character boxes.

「水平仪／水平儀」使用小型补充字库，避免缺字方框。

## Remembering the selected page / 记住当前页面

The rear monitor returns to the selected photo DISP page and its components when it wakes. After a power cycle, the camera restores the last saved page. If that page is disabled, it moves to the next enabled page in the cycle.

照片后屏唤醒后会恢复息屏前的 DISP 页面及其组件。关机再开机时，相机会恢复上次保存的页面。如果该页已禁用，便按循环顺序显示下一个启用页。

Page settings and component choices are stored in `EXTENSIONS/DISPDEV.CFG` on the card that loaded `Z72APP.BIN`. Once you stop switching pages for at least 0.4 seconds, the module saves the final selection to `EXTENSIONS/DISPPAGE.CFG` on the same card when the display is idle.

页面开关和组件设置保存在加载 `Z72APP.BIN` 的卡上的 `EXTENSIONS/DISPDEV.CFG`。停止切页至少 0.4 秒后，模块会在显示空闲时把最后选中的页号保存到同卡的 `EXTENSIONS/DISPPAGE.CFG`。

## Verification / 验证

**Hardware verified:** on November 13, 2026, the user confirmed the 47,708-byte complete combined build, including the seven-item root menu, Chinese/English labels, and the global battery percentage switch. Enabling the setting saves the 80-byte v9 configuration; v1–v8 records leave it off and retain the existing page selections. Local menu/configuration and native icon-restoration checks passed.

**已实机验证：** 2026-11-13，用户确认 47,708 字节完整组合版本的七项主菜单、中英文标签和全局电量百分比开关通过实机验证。启用后采用 80 字节的 v9 配置，v1–v8 旧配置默认关闭此项并保留已有页面选择。本地菜单、配置和原厂电量图标恢复检查通过。

On November 13, 2026, the user confirmed the 42,748-byte combined build passed testing on a Z 7II. This update adds the independent focal-length switch, corrected native list columns and scrollbar, and the `--` submenu indicator to the previously verified custom DISP cycle, native information page, focus-operation masks, and horizon label.

2026-11-13，用户确认 42,748 字节完整组合版本已通过 Z 7II 实机验证。此次更新在此前已验证的自定义 DISP 循环、原厂参数信息页、对焦期间 LCD 显示掩码修订及「水平仪」标签基础上，增加独立焦距开关、修正原厂列表列布局与滚动条，并将子菜单入口标为 `--`，状态为**已实机验证**。

Local checks execute native visibility and input instructions, including 153 legacy visibility cases, 240 detailed-information cases, both LCD mask banks, information-page transitions, and restoration outside photo LCD live view. Menu/configuration checks cover 48 selections, legacy records, v8 persistence, reset, and last-page protection. Native list checks cover the final row, scrollbar geometry, visibility, and movement between both pages. Language checks cover 36 banks, 864 labels, and 165 glyph outlines.

本地检查执行原厂可见性及按键指令，覆盖 153 个原有显示组合、240 个细分信息组合、两组 LCD 掩码、参数页往返及退出恢复；菜单和配置检查覆盖 48 次选择、旧记录、v8 保存、恢复预设和最后一页保护。原厂列表检查覆盖末项选择、滚动条范围、显示及两页间移动。语言检查覆盖 36 个语言表、864 条标签及 165 个字形轮廓。

## 版本更新 / Version history

### v0.33.2

- 修复照片后屏自定义 DISP 开启水平仪时，切换到「静音拍摄」后静音图标消失的问题。静音图标跟随当前预设的「其他信息」开关。
- Fixed a missing Silent photography icon on custom photo DISP pages when the virtual horizon was enabled. The icon follows the current preset’s Other information setting.

### v0.33.1

- 修复照片后屏唤醒后自定义 DISP 可能回到第一页的问题。2026-12-11 在 Z 7 II 上确认，选择「极简」后，息屏再唤醒仍显示极简页。
- Fixed an issue that could reset Custom DISP to the first page when the rear monitor woke up in photo mode. A Z 7 II test on December 11, 2026 confirmed that the Minimal page stayed selected after wake-up.

### v0.31.0

- 修复照片切换到视频时，自定义 DISP 可能把照片参数信息页写入视频页码的问题。视频模式使用原厂 DISP 循环，返回照片模式后恢复自定义页面。2026-12-08 已通过 Z 7II 实机验证。
- Fixed a photo-to-movie handoff that could apply the photo information page to the movie DISP cycle and freeze the camera. Movie mode uses the stock DISP cycle, and Custom DISP resumes in photo mode. Verified on a Z 7II on December 8, 2026.

### v0.28.1

- 隐藏剩余可拍摄张数时，数字和括号一起消失。2026-12-04 已在 Z 7II 实机确认极简页和构图页隐藏张数及括号，切回标准页后完整恢复。
- Hiding the remaining shot count also hides its brackets. A Z 7II hardware test on December 4, 2026 confirmed that both disappear on the Minimal and Composition pages and return on the Standard page.

### v0.26.1

- 眼感切换期间暂缓自定义网格刷新，回到后屏且渲染器空闲后应用当前预设。实机对比反馈取景及眼感切换略快。
- Custom grid refresh waits until the rear LCD is active and the renderer is idle. The on-camera comparison reported a modest improvement in live view and eye-sensor switching.

### v0.26.0

- 照片后屏的各套自定义 DISP 预设可独立选择网格样式，右栏显示当前选择。
- 水平仪开启时，快门类型、白平衡和防抖图标跟随该预设的「其他信息」开关。2026-12-01，用户确认 `preview.54-disp.3` 试机包通过实机验证。
- Each photo rear-LCD Custom DISP preset can select its own grid style and show the selection in the right column.
- Shutter type, white balance, and vibration reduction follow the preset’s Other information setting when the virtual horizon is enabled. The user verified the `preview.54-disp.3` trial on camera on December 1, 2026.

### v0.1.0-preview.54

- 修复水平仪开启时，焦距左侧的防抖手形图标消失的问题。开启机身减震和该预设的「其他信息」即可显示图标，焦距仍由独立开关控制。2026-12-01 已通过 Z 7II 实机验证。
- Restores the vibration reduction hand icon beside the focal length when the virtual horizon is enabled. The preset’s Other information setting controls the icon when vibration reduction is on. Focal length remains independently selectable. Verified on a Z 7II on December 1, 2026.

### v0.1.0-preview.44

- 调整 ISO 或曝光补偿时保留当前自定义页面及实时直方图。按住 ISO 键时，即使预设关闭 ISO 显示，也会临时显示原厂 ISO 调整信息。松开后恢复预设。
- Keeps the current Custom DISP page and its live histogram visible during ISO and exposure compensation adjustments. Holding the ISO button temporarily shows the native ISO adjustment text even when the preset hides ISO. Releasing the button restores the preset.

### v0.1.0-preview.42

- 切换自定义页面时立即刷新网格，离开自定义页面时恢复所选网格。
- Refreshes the framing grid when switching Custom DISP pages and restores the selected grid when leaving them.

### v0.1.0-preview.15

- 全局「电量百分比显示」支持视频待机和录制时持续显示。
- The global Battery percentage display setting keeps the percentage visible in movie standby and during recording.

### v0.1.0-preview.10

- 在「参数信息页」下方加入全局「电量百分比显示」，与四套显示预设独立设置。
- Added the global Battery percentage display switch below Information display, independent of the four presets.

### v0.1.0-preview.9

- 加入独立的「焦距显示」开关，修正原厂列表布局与滚动条，子菜单入口显示「--」。
- Added the separate Focal length display switch, corrected the menu columns and scrollbar, and used -- to mark submenu entries.

### v0.1.0-preview.8

- 首次为照片模式后屏加入四套自定义 DISP 预设，支持独立选择显示组件，并可将原厂参数信息页纳入循环。
- Added four rear-screen Custom DISP presets for photo mode, with independently selectable display components and an option to include the native information display in the cycle.
- 提供细分拍摄信息、恢复预设和最后一页保护，调整对焦期间的后屏显示掩码。
- Added detailed shooting-information settings, preset reset, and protection against disabling the last page. Updated rear-screen visibility while focusing.
