# Exposure graph and virtual horizon / 曝光图表与水平仪

## v0.33.0 曝光图表 / Exposure graph

在「自定义设定菜单 → d19 自定义 LCD 拍摄显示 → 曝光图表」选择「直方图」或「波形图」。默认是直方图。父菜单右侧显示 `--`，子菜单打开时定位到当前选项。设置保存到实际加载模块的卡上的 `EXTENSIONS/EXPOSURE.CFG`，照片与视频共用。

- **照片取景**使用 DISP 切到直方图页或水平仪页。启用自定义 DISP 时，后屏仍按每页的「直方图」开关显示所选图表。
- **视频取景**在待机时用 DISP 切到原厂直方图页。开录和停录后，该页继续显示所选图表。

波形图的横轴对应画面从左到右，纵轴对应从暗到亮。波形读取取景画面的亮度。

In **Custom Settings Menu → d19 Custom monitor shooting display → Exposure graph**, choose **Histogram** or **Waveform**. Histogram is the default. The menu row shows `--`, and the submenu opens on the current selection. Photo and movie modes share the setting stored in `EXTENSIONS/EXPOSURE.CFG` on the card that loaded the module.

In photo mode, press DISP to reach the histogram or virtual horizon page, or enable Histogram on a Custom DISP page. In movie mode, use the native histogram page. The selected graph is available in standby and during recording.

2026-12-10，Z 7 II 实机确认照片取景、视频待机和录制时均可正常显示所选图表，菜单右侧显示 `--`。下图为照片取景时的波形图，画面同时启用了加亮显示。

![Z 7 II 照片取景后屏右下角显示亮度波形图，画面同时显示加亮条纹](images/z7ii-exposure-waveform.png)

## 照片水平仪同显 / Photo virtual horizon overlay

In photo mode, press DISP to select the virtual horizon page on the rear screen or in the electronic viewfinder. The module adds the camera’s live histogram to that page and retains the framing grid and its saved settings.

在照片模式使用后屏或电子取景器，按 DISP 切到水平仪页即可同时查看原厂实时直方图。组合版保留取景网格和已保存的网格设置。

When [Custom DISP pages](custom-disp.md) is enabled for a display, its active preset controls the histogram and virtual horizon. The viewfinder uses its native DISP cycle by default.

后屏与取景器分别遵循各自的[自定义 DISP 页面](custom-disp.md)预设中的「直方图」和「水平仪」开关。取景器默认使用原厂 DISP 循环。

The module limits the histogram refresh rate and skips extra draws while a display switch is pending or the renderer is busy.

模块限制直方图的刷新频率，并在等待切换显示器或渲染繁忙时跳过追加绘制。

## Hardware verification / 实机验证

On November 10, 2026, the tester confirmed the overlay on the rear screen and in the viewfinder in photo mode. The tester also passed the follow-up test of automatic switching between the two displays with the overlay active.

2026-11-10，测试者确认照片模式下的后屏和电子取景器均可同显，开启同显后两者之间的自动切换也通过了实机复测。

![Histogram, virtual horizon, and framing grid on the Z 7II rear screen](images/z7ii-histogram-horizon-hardware-2026-11-10.jpg)

![Histogram, virtual horizon, and framing grid in the Z 7II electronic viewfinder](images/z7ii-histogram-horizon-evf-hardware-2026-11-10.png)

## 版本更新 / Version history

### v0.36.0

- 修复电子取景器在对焦后偶尔由波形图跳回原厂直方图的问题。取样暂时中断时保留波形图底网，有效采样恢复后继续更新曲线。
- Fixed an issue where the viewfinder could switch from the waveform to the camera’s histogram after focusing. The waveform grid remains visible during sampling gaps, and the trace resumes when a valid sample arrives.

### v0.33.1

- 修复先进入 Open Gate 后可能无法选择或保存波形图的问题。现在可在 OG 25 取景时选择「设定菜单 → 曝光图表 → 波形图」，再按 DISP 切到图表页。[Open Gate 视频](movie-open-gate.md#v0331)
- Fixed an issue that could prevent selecting or saving Waveform after entering Open Gate. In OG 25 live view, select **Setup Menu → Exposure graph → Waveform**, then press DISP to display the graph. [Open Gate](movie-open-gate.md#v0331)

### v0.33.0

- 新增曝光图表，在照片取景、视频待机和录制时可显示直方图或亮度波形图。
- Added a choice of histogram or luma waveform for photo live view, movie standby, and recording.

### v0.1.0-preview.44

- 调整 ISO 或曝光补偿时，自定义 DISP 页面上的实时直方图继续显示。
- Keeps the live histogram visible on Custom DISP pages while adjusting ISO or exposure compensation.

### v0.1.0-preview.42

- 将照片直方图叠加和旋转限制在照片取景，切换到视频时停止额外刷新。
- Limits the photo histogram overlay and rotation to photo live view and stops extra refreshes in movie mode.

### v0.1.0-preview.10

- 优化竖拍直方图绘制，将相邻等高的柱形合并绘制。
- Draws adjacent columns of equal height together to reduce portrait histogram drawing operations.

### v0.1.0-preview.8

- 后屏直方图和水平仪可按自定义 DISP 预设独立显示。
- Added independent rear-screen histogram and virtual horizon switches to each Custom DISP preset.

### v0.1.0-preview.5

- 后屏实时直方图随竖拍界面转正。
- The rear-screen live histogram now rotates with the portrait display.
- 正式组合包停止导出水平仪和直方图的测试日志。
- Removed histogram and virtual horizon diagnostic log export from the combined package.

### v0.1.0-preview.4

- 电子取景器的水平仪页也可显示实时直方图，支持与后屏自动切换。
- Added the live histogram to the viewfinder’s virtual horizon page, including automatic switching between the viewfinder and rear screen.
- 限制额外绘制频率，在切换显示设备或渲染繁忙时跳过追加刷新。
- Limited the extra drawing rate and deferred refreshes while the display switches or the renderer is busy.

### v0.1.0-preview.2

- 首次在照片模式的后屏水平仪页叠加实时直方图。
- Added the live histogram to the rear-screen virtual horizon page in photo mode.
