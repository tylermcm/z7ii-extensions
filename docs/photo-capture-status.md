# 照片拍摄状态图标 / Photo capture status icons

启用[像素变化拍摄](pixel-shift.md)、[预拍摄](jpeg-pre-capture.md)、[陷阱对焦](trap-focus.md)、[自动拍摄](auto-capture.md)或[数码增距](digital-teleconverter.md)后，对应图标会在照片取景中自动显示。后屏通常显示在 **i** 图标上方，遇到原厂控件占位时会让开。像素变化拍摄图标还显示当前的拍摄张数，自动拍摄图标是对焦框内的「A」，数码增距图标显示当前倍率，后屏上位于左侧，取景器中位于画面上方的黑边内、电池图标旁。最多同时显示三个图标，顺序为数码增距、像素变化拍摄、预拍摄、陷阱对焦、自动拍摄，排在后面的先隐藏。自动拍摄开启时陷阱对焦暂停，其图标不显示。图标随功能状态更新，设置仍在各自的功能菜单中。

In photo live view, an icon appears automatically when [Pixel shift shooting](pixel-shift.md#english), [Pre-capture](jpeg-pre-capture.md), [Trap focus](trap-focus.md#english), [Auto capture](auto-capture.md#english), or the [Digital teleconverter](digital-teleconverter.md#english) is enabled. On the rear screen, it normally appears above the **i** icon and moves aside when a stock control occupies that area. The pixel shift icon shows the selected shot count. Auto capture shows an A inside focus brackets, and the teleconverter shows its factor: at the left edge of the rear screen, and beside the battery in the black bar above the viewfinder picture. At most three icons appear at once, in this order: teleconverter, pixel shift, pre-capture, trap focus, Auto capture; the last ones are left out first. Trap focus pauses while Auto capture is on, and so does its icon. Each feature's settings remain in its own menu.

预拍摄开启后显示带时钟的待机图标。开始缓存后图标亮起绿点，缓存结束后回到待机样式。

When Pre-capture is enabled, the clock icon appears in standby. A green dot lights up while frames are being buffered and clears when buffering ends.

| 像素变化拍摄 / Pixel shift | 预拍摄 / Pre-capture | 陷阱对焦 / Trap focus |
| --- | --- | --- |
| ![右侧显示四张像素变化拍摄图标 / Four-shot pixel shift icon on the right](images/photo-capture-status/pixel-shift.jpg) | ![右侧显示带时钟的预拍摄图标 / Pre-capture icon with a clock on the right](images/photo-capture-status/pre-capture.jpg) | ![右侧显示准星形陷阱对焦图标 / Trap focus icon on the right](images/photo-capture-status/trap-focus.jpg) |

## 版本更新 / Version history

### v0.37.0

- 新增自动拍摄状态图标。后屏图标行移到 **i** 上方，切换 DISP 页面或自定义 DISP 预设后会重绘。
- Added the Auto capture icon. The rear-screen icon row moves above **i** and is redrawn after a DISP page or custom DISP preset change.

### v0.36.0

- 修复开始预拍摄时，照片实时取景中的预拍图标偶尔被界面重绘擦掉的问题。已通过 Z 7 II 实机验证。
- Fixed an issue where a live view redraw could erase the pre-capture icon when buffering started. Verified on a Z 7 II.

### v0.30.0

- 照片取景新增像素变化拍摄、预拍摄和陷阱对焦的状态图标。
- Added photo live-view status icons for pixel shift, pre-capture, and trap focus.
