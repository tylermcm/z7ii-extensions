# Framing grid / 取景网格

Nikon Z 7II · 2026-11-10

Original camera-screen photos provided by the tester show the current five-option menu, the grid styles, and the view with the grid switched off.

以下为测试者提供的原始实机照片，展示当前五项菜单、各网格样式及关闭网格后的画面。

The tester confirmed the 2×2 grid and the five-option menu order on the combined module.

测试者已实机确认组合版的 2×2 显示和五项菜单顺序。

## Usage / 使用

In d12 (listed as d13 in this fork), choose Off, 2×2, 3×3, 4×4, 6×6, or Golden ratio. The 2×2 option draws one horizontal and one vertical line through the center (a center cross). Golden ratio is the phi grid: lines at 0.382 and 0.618 of the frame. 6×6 draws five lines each way with Nikon's own grid renderer. Golden spiral (four corners), golden triangles (two directions) and dynamic symmetry are drawn by the module on the rear monitor: see [composition guides](composition-guides.md). The selected type is saved to `EXTENSIONS/GRIDDEV.CFG` and restored after restart.

在原厂 d12「取景网格显示」中选择关闭、2×2、3×3、4×4 或黄金分割。2×2 在取景画面中央绘制一横一竖。所选类型保存到 `EXTENSIONS/GRIDDEV.CFG`，重启后恢复。

### v0.46.0

在[自定义照片 DISP 或自定义视频 DISP](custom-disp.md)中，后屏和取景器的每一页都能单独选择网格。选「跟随 d12」会使用上面的全局设置。选具体样式会覆盖该页的 d12 设置。视频后屏选择 3×3 时，退出菜单后取景画面应有两横两竖。

[Custom photo DISP and Custom movie DISP](custom-disp.md#english) let you choose a grid for each monitor or viewfinder page. **Follow d12** uses the global setting above. Selecting a pattern overrides d12 for that page. A 3×3 movie grid shows two horizontal and two vertical lines when you exit the menu.

## Grid menu / 五项菜单

The photo shows Nikon’s code d12, now d13. / 照片中为原厂编号 d12，现为 d13。

![Off, 2×2, 3×3, 4×4, and Golden ratio in the grid menu](images/z7ii-grid-five-option-menu-hardware-2026-11-10.jpg)

## 2×2 grid / 2×2 网格

![2×2 grid with histogram and virtual horizon on the rear screen](images/z7ii-grid-2x2-hardware-2026-11-10.jpg)

## 3×3 grid / 九宫格

![3×3 grid / 九宫格](images/z7ii-grid-thirds-hardware-2026-11-10.jpg)

## 4×4 grid / 4×4 网格

![4×4 grid / 4×4 网格](images/z7ii-grid-four-hardware-2026-11-10.jpg)

## Golden ratio / 黄金分割

![Golden ratio / 黄金分割](images/z7ii-grid-golden-hardware-2026-11-10.jpg)

## Off / 关闭网格

![Off / 关闭网格](images/z7ii-grid-off-hardware-2026-11-10.jpg)

## 版本更新 / Version history

### v0.28.1

- 修复开机时原厂网格先出现、九宫格延后恢复的问题。
- Fixed the delay between the stock grid appearing and the saved 3×3 grid taking over at startup.

### v0.1.0-preview.42

- 修复切换自定义 DISP 页面时网格未立即刷新的问题，退出自定义页面后恢复所选网格。
- Refreshes the grid when switching Custom DISP pages and restores the selected grid when leaving those pages.

### v0.1.0-preview.6

- d12 的「黄金分割」随相机语言显示简体中文、繁体中文或英文。
- The d12 Golden ratio option follows the camera language in Simplified Chinese, Traditional Chinese, and English.

### v0.1.0-preview.5

- 取景网格随竖拍显示一起发布，停止导出测试用的 Z72TRACE.LOG。
- Bundled the framing grid with portrait display and removed the Z72TRACE.LOG diagnostic export.
- 网格改为使用组合模块的共用 SD 设置，重启时按已保存样式恢复。
- The framing grid uses the combined module's shared SD settings to restore the saved style at startup.

### v0.1.0-preview.3

- 加入 2×2 中心十字网格。d12 按关闭、2×2、3×3、4×4、黄金分割排列。
- Added a centered 2×2 crosshair and ordered d12 as Off, 2×2, 3×3, 4×4, and Golden ratio.

### v0.1.0-preview.1

- 首次发布 d12 扩展，提供关闭、3×3、4×4 和黄金分割，并保存所选样式。
- Added Off, 3×3, 4×4, and Golden ratio to d12. The selected style is restored at startup.
