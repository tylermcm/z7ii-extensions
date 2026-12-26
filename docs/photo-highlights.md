# Photo shooting highlights / 照片拍摄加亮显示

Highlight stripes mark bright areas during photo live view on both the rear LCD and electronic viewfinder. The photo settings are independent of the camera’s native movie highlight settings.

照片模式取景时，可在后屏 LCD 和电子取景器中以斑马纹标出高亮区域。照片设置与原厂视频加亮显示设置相互独立。

At the bottom of the Photo Shooting Menu, scroll past **Silent photography** to **Photo shooting highlights**. The entry opens the display-pattern and highlight-threshold settings. The entry shows ON or OFF; the settings page shows the selected striped ON symbol or OFF and the numeric threshold. The labels follow the camera’s language in English, Simplified Chinese, and Traditional Chinese, with English for other languages.

在照片拍摄菜单底部的「静音拍摄」之后打开「照片拍摄加亮显示」，可分别设置「显示图案」和「加亮阈值」。入口右侧显示 ON 或 OFF；功能页面显示当前斑马纹图案及 ON，或 OFF，以及具体阈值。标签支持简体中文、繁体中文和英文，其他相机语言使用英文。

| Setting / 设置 | Choices / 选项 | Default / 默认值 |
| --- | --- | --- |
| Display pattern / 显示图案 | Pattern 1, Pattern 2, Off / 图案 1、图案 2、关闭 | Off / 关闭 |
| Highlight threshold / 加亮阈值 | 255, 248, 235, 224, 213, 202, 191, 180 | 248 |

Preferences are saved in `EXTENSIONS/ZEBRADEV.CFG` on the module card. LCD and EVF use the same photo preferences; switching displays restores the parameters for the selected output.

设置保存在加载卡的 `EXTENSIONS/ZEBRADEV.CFG`。LCD 与取景器共用照片加亮设置，切换显示设备时恢复对应参数。

[Custom DISP pages](custom-disp.md) can hide or allow photo highlights for each monitor or viewfinder preset. Both outputs share the saved pattern and threshold.

[自定义 DISP 页面](custom-disp.md)可分别为后屏和取景器的每个预设关闭或允许显示照片加亮，图案与阈值仍然共享。

## Verification / 验证

Photo highlight display on LCD and EVF has been verified on a Z 7II. The Simplified Chinese and English menu labels, pattern indicator, and numeric threshold were also verified on camera.

照片加亮显示已在 Z 7II 的 LCD 和电子取景器上通过实机验证。简体中文和英文菜单标签、图案状态及阈值数值也已实机验证。

## Photo live view / 照片取景画面

![Photo live view with highlight stripes, framing grid, histogram and virtual horizon](images/z7ii-photo-highlights-live-view.jpg)

## 旧版设定菜单截图 / Earlier Setup Menu

![Simplified Chinese photo shooting highlights entry with ON status](images/z7ii-photo-highlights-setup-zh-cn.jpg)

![English photo shooting highlights entry with ON status](images/z7ii-photo-highlights-setup-en.jpg)

## Pattern and threshold / 图案与阈值

![Simplified Chinese display pattern and highlight threshold settings](images/z7ii-photo-highlights-settings-zh-cn.jpg)

![English display pattern and highlight threshold settings](images/z7ii-photo-highlights-settings-en.jpg)

## 版本更新 / Version history

### v0.1.0-preview.44

- 取景中调整 ISO 或曝光补偿时保留加亮显示。
- Keeps photo highlights visible during ISO and exposure compensation adjustments.

### v0.1.0-preview.42

- 关闭加亮且没有活动绘制时，跳过电子取景器的加亮刷新。
- Skips EVF highlight refreshes when highlights are off and nothing is being drawn.

### v0.1.0-preview.10

- 优化照片加亮的刷新。关闭图案时跳过取景帧处理，启用时复用已应用的取景状态，减少重复更新。
- Optimized highlight refreshes by skipping live-view frame processing when the pattern is off and reusing the applied display state to cut redundant updates.

### v0.1.0-preview.8

- 后屏自定义 DISP 预设可按页控制加亮显示，沿用同一套图案与阈值设置。
- Custom DISP presets can show or hide highlights per rear-screen page using the shared pattern and threshold settings.

### v0.1.0-preview.7

- 首次在照片模式的后屏和电子取景器中加入加亮显示，可在设定菜单选择图案与阈值。
- Added photo highlights to the rear screen and electronic viewfinder with selectable patterns and thresholds in the Setup Menu.
