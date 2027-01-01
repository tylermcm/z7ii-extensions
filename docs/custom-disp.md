# 自定义 DISP 页面 / Custom DISP pages

v0.46.0 · 已在 Z 7II 实机验证。照片和视频各有独立的后屏和取景器配置。每套配置可编辑 **5 个页面**，并分别记住上次使用的页面。左侧预览随右侧选择更新。

[English](#english) · [实机截图 / Screenshots](#实机截图--on-camera-screenshots) · [配置文件 / Files](#remembering-the-selected-page--记住当前页面)

## 设置与保存

1. 打开 **自定义设定菜单 → d18 自定义照片 DISP** 或 **d19 自定义视频 DISP**，再选 **后屏 (LCD)** 或 **取景器 (EVF)**。预览上方显示当前设备、拍摄模式和 `CUSTOM ON/OFF`。
2. 向下滚过「显示 5」，勾选「自定义页面」。首次使用时默认关闭，四套配置均使用原厂页面。关闭后使用原厂 DISP 循环，可在「原厂页面设置」中单独配置焦距、简易曝光补偿、后屏电量百分比、水平仪样式和曝光图表。
3. 在页面列表按 **OK** 勾选参与循环的页面，至少保留一页。照片后屏另有原厂「参数信息页」，也可只保留这一页。按 **右键** 进入所选页面，按 **OK** 或 **右键** 更改组件。
4. **按两次 MENU 保存组件修改**。第一次在组件页完成编辑，第二次在页面列表保存整套配置。若只改了页面勾选，在列表按一次 MENU 即可。左键或返回箭头取消当前层的改动。保存失败时可留在页面重试。

在后屏右侧列表上下拖动，松手后列表会减速。可从勾选框起滑，滑动不会切换选项。惯性滚动时轻点一次停住，再点勾选框才会切换。轻点名称可选中该行，再点已选名称可进入页面或更改组件。这里无需开启「优雅动画」。

### 照片取景时切换后屏和取景器

使用眼感切换时，后屏和取景器会回到各自上次选中的 DISP 页面。即使取景器使用原厂页面，移开眼睛后也能直接复用后屏的自定义布局。切换时会保留后屏的电量百分比控件，简易曝光补偿读数和取景网格按当前页显示。无需更改现有设置。

## Shooting information / 拍摄信息

快门速度、光圈、ISO、拍摄模式、释放模式（视频中为视频信息）、对焦信息、其他信息、[焦距](focal-length.md)和简易曝光补偿可逐项选择。想要简洁的曝光信息页，可以只勾选快门速度、光圈和 ISO。按住 ISO 键仍可临时查看感光度。对焦框和原厂警告沿用机身规则。

| 组件 / Item | 选择 / Choices |
| --- | --- |
| [水平仪 / Virtual horizon](virtual-horizon.md) | 关闭、A、B、C · Off, A, B, C |
| [曝光图表 / Exposure graph](histogram-horizon.md) | 关闭、直方图、波形图，可与水平仪同显 · Off, histogram or waveform, with or without the horizon |
| [取景网格 / Framing grid](framing-grid.md) | 关闭、跟随取景网格设置、2×2、3×3、4×4、6×6、黄金分割 · Off, follow Framing grid display, 2×2, 3×3, 4×4, 6×6 or golden ratio |
| [电池电量 / Battery percentage](battery-percent.md) | 仅后屏 · Monitor only |
| [照片加亮 / Photo highlights](photo-highlights.md) | 照片专用，沿用已有图案及阈值 · Photo only, using the saved pattern and threshold |
| 音频电平 / Audio levels | 视频待机及录制 · Movie standby and recording |

选定具体网格样式后，即使 d12 关闭，该页也可显示网格。选「跟随 d12」时使用机身的网格设置。列表底部的「恢复预设」只重置该页的组件，保留它是否加入循环的选择。

「显示 1」到「显示 5」的预设分别侧重完整信息、曝光参数、水平仪与直方图、曝光图表和简洁取景。视频的前四页默认显示音频电平，照片的第四页默认启用照片加亮。升级后以保留的设置为准。

## Simple exposure comp display

「简易曝光补偿显示」在 ± 图标旁显示当前曝光补偿值，转动拨盘时同步更新。补偿归零后仍显示 `0.0`。照片原厂详细页开启此项后，数值取代曝光补偿标尺，手动测光和包围曝光仍使用标尺。视频待机和录制均支持显示补偿值。关闭此项后恢复原厂显示规则。

后屏横拍时，曝光补偿值和 ± 图标优先显示在底栏的光圈与 ISO 之间。下图中，`F2.8` 右侧的 `0.0` 就是当前曝光补偿值。若其他图标占用这段位置，补偿值会移到 **i** 按钮左侧。

![Z 7II 后屏实拍取景，曝光补偿 0.0 和 ± 图标位于 F2.8 与 ISO 800 之间](images/custom-disp/Z72S0234.png)

竖拍时可在状态图标下方查看。取景器中，数值位于 ISO 所在行的上方。

The number beside ± tracks exposure compensation as you turn the dial and remains visible at `0.0`. On the native detailed photo page it replaces the compensation scale. Manual metering and bracketing retain their scales. The readout also works in movie standby and recording. Turn it off to restore Nikon’s compensation display.

In landscape view on the monitor, the compensation value and ± icon appear between aperture and ISO. The screenshot shows `0.0` just to the right of `F2.8`. If another icon occupies this space, the readout moves to the left of the **i** button.

## English

In v0.46.0 each combination of photo or movie mode and monitor or viewfinder has its own five pages. The editor and movie grid were verified on a Z 7II.

1. Open **Custom Settings → d18 Custom photo DISP** or **d19 Custom movie DISP**, then select **Monitor (LCD)** or **Viewfinder (EVF)**. Check the mode and display above the preview.
2. Scroll past Display 5 to **Custom pages**. It starts off on all four displays, so you get Nikon’s page cycle until you turn it on. An asterisk on d18 or d19 shows that something differs from this default (it can be out of date until the next start), and **Reset custom settings** restores it. **Native display options** controls focal length, exposure compensation, monitor battery percentage, horizon style and graph type for that cycle.
3. Press **OK** to include or exclude a page. Keep at least one enabled. The photo monitor also supports Nikon’s Information display. Press **Right** to edit the selected page. Choose shutter speed, aperture, ISO, shooting mode, release mode or movie information, focus information, other information, focal length and compensation individually. The [table above](#shooting-information--拍摄信息) lists the overlays.
4. Press **MENU** once to finish editing a page and again in the page list to save. If you only changed which pages are enabled, press **MENU** once in the list. **Left** or the back arrow cancels changes at the current level. **Reset preset** restores a page’s items without changing its place in the cycle.

Display 1 starts with full information. Display 2 emphasizes exposure settings, Display 3 pairs the horizon with a histogram, Display 4 emphasizes the exposure graph and Display 5 starts clear. Movie pages 1–4 include audio levels by default. Photo Display 4 includes highlights. Upgrading retains existing choices.

Swipe in the right column to scroll, even over a checkbox. Tap once to stop a moving list, then tap a checkbox to toggle it. Tap a name to select it and tap the selected name to edit. The preview at left updates as you make changes. See the [on-camera screenshots](#实机截图--on-camera-screenshots) below.

### Switching between the monitor and viewfinder in photo mode

When the eye sensor switches displays, each display returns to its last selected DISP page. Even if you use Nikon’s standard viewfinder pages, moving your eye away brings back your custom monitor layout without rebuilding it. The camera keeps the monitor’s battery percentage indicator ready and shows exposure compensation and grid lines according to the active page. No setup changes are needed.

## Remembering the selected page / 记住当前页面

配置保存在加载 `Z72APP.BIN` 的卡上，目录为 `EXTENSIONS`（短文件名为 `Z72EXT`）。停留至少 0.4 秒后，模块在空闲时记住当前页。视频录制期间延后写入页号。若上次使用的页面已禁用，自动跳到下一启用页。

Settings live under `EXTENSIONS` (or `Z72EXT` for short filenames) on the card that loaded `Z72APP.BIN`. The module saves the selected page after at least 0.4 seconds at idle and defers this write while recording. If that page is disabled, DISP moves to the next enabled page.

| 配置 / Profile | 布局 / Layout | 当前页 / Selection |
| --- | --- | --- |
| 照片后屏 / Photo LCD | `DISPDEV.CFG` | `DISPPAGE.CFG` |
| 照片取景器 / Photo EVF | `EVFDISP.CFG` | `EVFPAGE.CFG` |
| 视频后屏 / Movie LCD | `VDISP.CFG` | `VDPAGE.CFG` |
| 视频取景器 / Movie EVF | `VEVFDISP.CFG` | `VEVFPAGE.CFG` |

升级前请备份设置目录。旧配置保留前四页及参数信息页的选择，显示 5 默认不加入旧循环。原有焦距、电量、曝光补偿、水平仪和图表设置用于迁移。保存后使用新格式，回退旧版时请一并恢复设置备份。

Back up the settings folder before upgrading. Existing profiles retain the first four pages and the information-page selection. Display 5 starts outside the old cycle. The editor imports previous focal length, battery, compensation, horizon and graph settings. Saving writes the new format. Restore your backup if you revert to an older module.

## 实机截图 / On-camera screenshots

以下截图来自 Z 7II 的编辑器。入口现已移到自定义设定的 d18 和 d19。左侧预览使用示例数值。右侧勾选表示这台相机的设置，首次使用时可能不同。

These Z 7II screenshots show the editor with sample readings. The rows are now d18 and d19 in the Custom Settings Menu. The check marks reflect the settings on this camera.

### 照片 / Photo

| 旧版设定菜单入口 · Earlier Setup Menu entry | 选择显示设备 · Select a display |
| --- | --- |
| ![设定菜单选中自定义照片 DISP](images/custom-disp/Z72S0248.png) | ![照片后屏和取景器分别显示 ON](images/custom-disp/Z72S0249.png) |

| 页面与预览 · Pages and preview | 逐项编辑 · Page items |
| --- | --- |
| ![照片 LCD 显示 1，预览包含电量百分比、照片加亮和直方图](images/custom-disp/Z72S0250.png) | ![照片 LCD 组件列表，选中快门速度](images/custom-disp/Z72S0251.png) |
| ![照片 EVF 显示 1，使用原厂电池图标](images/custom-disp/Z72S0252.png) | ![照片 EVF 组件列表，包含释放模式 CH](images/custom-disp/Z72S0253.png) |

### 视频 / Movie

| 旧版设定菜单入口 · Earlier Setup Menu entry | 选择显示设备 · Select a display |
| --- | --- |
| ![设定菜单选中自定义视频 DISP](images/custom-disp/Z72S0254.png) | ![视频后屏和取景器分别显示 ON](images/custom-disp/Z72S0255.png) |

| 页面与预览 · Pages and preview | 逐项编辑 · Page items |
| --- | --- |
| ![视频 LCD 显示 1，预览包含音频电平、波形图和 3×3 网格](images/custom-disp/Z72S0256.png) | ![视频 LCD 组件列表，包含视频信息 4K](images/custom-disp/Z72S0257.png) |
| ![视频 EVF 显示 1，预览包含音频电平与波形图](images/custom-disp/Z72S0258.png) | ![视频 EVF 组件列表，选中快门速度](images/custom-disp/Z72S0259.png) |

## Verification / 验证

### v0.44.0 信息分组历史 / Earlier shooting information groups

The user confirmed that the grouped shooting information works. QEMU checks covered the two menus, resetting Display 2, switching from monitor to viewfinder and back, and loading a saved Minimal preset. With Basic alone, both displays showed metering and the remaining shot count. Display 3 showed the virtual horizon on the monitor.

用户确认拍摄信息分组功能可用。QEMU 测试涵盖了两个菜单、重置显示 2、后屏与取景器之间的往返切换以及读取原有「极简」预设。仅开启「基本拍摄信息」时，后屏和取景器均显示测光模式和剩余可拍摄张数。后屏的显示 3 显示了水平仪。

In QEMU, the histogram buffer stayed empty on Display 4. Without a simulated lens, shutter speed was missing in some viewfinder captures. The full four-page DISP cycle was not tested in this run.

在 QEMU 中，显示 4 的直方图缓冲区始终为空。未模拟镜头时，部分取景器截图中未显示快门速度。本次未测试连续按 DISP 完整循环四个页面。

### v0.43.0 EVF 实机验证 / EVF hardware verification

以下实机测试与截图来自上游 v0.43.0。本分支的对应页面为「显示 1」到「显示 4」。

The following test and screenshots are from upstream v0.43.0. In this fork the corresponding presets are Display 1 through Display 4.

Z 7 II 实机已验证 EVF 从「曝光」正常切回「标准」，以及眼感来回切换后，后屏和 EVF 分别恢复各自选中的页面。 [PR #39](https://github.com/JKWTCN/z7ii-extensions/pull/39)

A Z 7 II hardware test confirmed that EVF DISP cycles from Exposure back to Standard and that each display restores its selected page after switching with the eye sensor.

<img src="images/z7ii-disp-lcd-evf-setup.png" alt="设定菜单中的 LCD 和 EVF 自定义拍摄显示入口，两项均为 ON / Separate monitor and EVF Setup Menu entries, both On" width="480">

LCD 和 EVF 在设定菜单中各有一个入口。 / The monitor and EVF have separate Setup Menu entries.

<img src="images/z7ii-evf-disp-pages.png" alt="EVF 自定义页面菜单，列出标准、极简、构图和曝光 / The EVF menu lists Standard, Minimal, Composition, and Exposure" width="480">

EVF 页面开关。截图中只启用了「标准」。 / The EVF page switches, with only Standard enabled in this screenshot.

<img src="images/z7ii-evf-disp-standard.png" alt="EVF 标准页设置，网格 3×3，直方图、水平仪及照片加亮均已开启 / EVF Standard preset with 3×3 grid, histogram, virtual horizon, and highlights enabled" width="480">

EVF「标准」页的组件设置。 / Component settings for the EVF Standard preset.

### 早期后屏版本 / Earlier rear monitor builds

**Hardware verified:** on November 13, 2026, the user confirmed the 47,708-byte complete combined build, including the seven-item root menu, Chinese/English labels, and the global battery percentage switch. Enabling the setting saves the 80-byte v9 configuration; v1–v8 records leave it off and retain the existing page selections. Local menu/configuration and native icon-restoration checks passed.

**已实机验证：** 2026-11-13，用户确认 47,708 字节完整组合版本的七项主菜单、中英文标签和全局电量百分比开关通过实机验证。启用后采用 80 字节的 v9 配置，v1–v8 旧配置默认关闭此项并保留已有页面选择。本地菜单、配置和原厂电量图标恢复检查通过。

On November 13, 2026, the user confirmed the 42,748-byte combined build passed testing on a Z 7II. This update adds the independent focal-length switch, corrected native list columns and scrollbar, and the `--` submenu indicator to the previously verified custom DISP cycle, native information page, focus-operation masks, and horizon label.

2026-11-13，用户确认 42,748 字节完整组合版本已通过 Z 7II 实机验证。此次更新在此前已验证的自定义 DISP 循环、原厂参数信息页、对焦期间 LCD 显示掩码修订及「水平仪」标签基础上，增加独立焦距开关、修正原厂列表列布局与滚动条，并将子菜单入口标为 `--`，状态为**已实机验证**。

Local checks execute native visibility and input instructions, including 153 legacy visibility cases, 240 detailed-information cases, both LCD mask banks, information-page transitions, and restoration outside photo LCD live view. Menu/configuration checks cover 48 selections, legacy records, v8 persistence, reset, and last-page protection. Native list checks cover the final row, scrollbar geometry, visibility, and movement between both pages. Language checks cover 36 banks, 864 labels, and 165 glyph outlines.

本地检查执行原厂可见性及按键指令，覆盖 153 个原有显示组合、240 个细分信息组合、两组 LCD 掩码、参数页往返及退出恢复；菜单和配置检查覆盖 48 次选择、旧记录、v8 保存、恢复预设和最后一页保护。原厂列表检查覆盖末项选择、滚动条范围、显示及两页间移动。语言检查覆盖 36 个语言表、864 条标签及 165 个字形轮廓。

## 版本更新 / Version history

### v0.49.0

- 修复机身 d12 开启时，后屏自定义照片 DISP 的取景网格在 H+ 连拍中闪烁的问题。设为「关闭」的页保持隐藏，选定样式的页保持该样式，「跟随 d12」继续使用机身设置。已通过 Z 7 II 实机验证。
- Fixed framing-grid flicker during H+ bursts on custom photo monitor pages when d12 was enabled. Pages set to **Off** keep the grid hidden, pages with a selected pattern keep that pattern, and **Follow d12** uses the camera setting. Verified on a Z 7 II.

### v0.47.0

- 照片后屏使用测光或对焦组合快捷键时保留当前 DISP 预设。关闭该页的「其他信息」后，调整测光或从 i 菜单返回取景时，右下角的张数和括号保持隐藏。启用「电池电量 (%)」的页面在调整对焦模式时继续显示百分比。已通过 Z 7 II 实机验证。
- The photo monitor keeps the selected DISP preset while you use the metering or focus shortcut. With **Other information** off, the shot count and brackets stay hidden during metering adjustments and when returning from the i menu. With **Battery percentage** enabled, the percentage remains visible during focus adjustments. Verified on a Z 7 II.

### v0.46.0

- 照片和视频各自为后屏和取景器提供 5 个可编辑的 DISP 页面。左侧预览布局，右侧可触摸滚动、逐项勾选。焦距、简易曝光补偿、后屏电量百分比、水平仪和曝光图表均可按页设置。修复视频取景网格可能回到 4×4 的问题。
- Photo and movie modes now each offer five editable DISP pages per display. Preview the layout on the left and scroll or tap individual items on the right. Each page controls focal length, compensation, monitor battery percentage, horizon and graph settings. Fixed movie live view reverting to a 4×4 grid.

### v0.45.0

- 新增[简易曝光补偿显示](#simple-exposure-comp-display)，照片和视频可分别开启。开关已通过 Z 7 II 实机验证。 [PR #52](https://github.com/JKWTCN/z7ii-extensions/pull/52)
- Added separate photo and movie switches for [Simple exposure comp display](#simple-exposure-comp-display). Verified on a Z 7 II.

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
