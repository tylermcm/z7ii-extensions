# Focal length display / 焦距显示

Show the current focal length in photo live view with an electronically reporting lens, including lenses whose zoom ring is turned manually. The value comes from the camera's live lens properties; taking a photo or reading an EXIF file is not required.

照片取景支持显示电子镜头报告的当前焦距，包括手动转动变焦环的普通变焦镜头。直接读取机身的实时镜头属性，无需先拍照或读取 EXIF 文件。

**Custom Settings Menu → d19 Custom monitor shooting display → Focal length display** switches the feature on or off for photo and movie modes. The switch is saved in `EXTENSIONS/FOCALDEV.CFG` on the module card.

「自定义设定菜单 → d19 自定义 LCD 拍摄显示 → 焦距显示」可统一开关照片和视频中的焦距显示，设置保存在加载卡的 `EXTENSIONS/FOCALDEV.CFG`。

- Retains the native focal-length text widget, font, and `24mm` / `24.5mm` formatting. LCD text follows Auto rotate info; the viewfinder uses its native landscape layout.
- On custom photo DISP pages, enable **Detailed shooting info** to include the focal length. Display 2 hides this group by default.
- Native DISP pages retain their original focal-text visibility policy. Power-zoom lenses retain the native update path; this feature does not enable the W/T control bar.
- Missing, noncommunicating, or invalid lens data is hidden. The extension does not change the image or its EXIF metadata.

- 沿用原厂焦距文字控件、字体及 `24mm`／`24.5mm` 格式。LCD 文字遵循「自动旋转信息显示」，取景器使用原厂横向布局。
- 在自定义照片 DISP 页面中开启「详细拍摄信息」可显示焦距。显示 2 默认关闭该组。
- 原厂 DISP 页面保留焦距文字的原有可见性规则。电动变焦镜头继续走原厂更新流程，不会额外开启 W/T 控制条。
- 无镜头、无电子通信或焦距无效时隐藏，不改变照片及 EXIF 信息。

## Verification / 验证

**Hardware verified.** On November 13, 2026, the user confirmed the 42,748-byte combined build passed camera testing. The supplied photo shows `24mm` alongside the histogram and virtual horizon. The same build includes the independent focal-length setting and corrected scrolling menu.

**已实机验证。** 2026-11-13，用户确认 42,748 字节完整组合版本通过实机验证。提供的照片显示 `24mm` 焦距与直方图、水平仪同时显示；同一版本包含独立焦距开关和修正后的菜单滚动布局。

![Hardware-verified 24mm focal length with histogram and virtual horizon / 已实机验证的 24mm 焦距、直方图及水平仪同显](images/z7ii-focal-length-hardware-2026-11-13.png)

Local checks execute the native visibility, layout, and formatting paths with modeled lens and paint services. They cover changing focal values, integer/fractional formatting, invalid lens data, context exclusions, both LCD mask banks, independent DISP selection, and the native EVF style.

本地检查执行原厂可见性、布局和格式化流程，镜头和图形服务使用替身，覆盖焦距变化、整数／小数格式、无效镜头数据、显示上下文排除、两组 LCD 掩码、独立 DISP 选择及原厂取景器字体。

## 版本更新 / Version history

### v0.37.0

- 修复部分转接镜头在照片取景中先显示正确焦距、随后跳回 `0mm` 或反复跳字的问题。原厂控件提交文字前使用实时焦距，镜头短暂上报 `0` 时保留本次连接中最近一次有效读数。已通过 FTZ II 转接 500mm f/5.6 的 Z 7 II 实机验证。
- Fixed focal length reverting to `0mm` or flickering in photo live view with some adapted lenses. The native widget uses live focal length and keeps the last valid reading for the current lens connection when the adapter briefly reports zero. Verified on a Z 7 II with an FTZ II and a 500mm f/5.6 lens.

### v0.1.0-preview.54

- 修复自定义水平仪页焦距左侧的防抖图标，图标由「其他信息」控制。[实机记录](custom-disp.md#v010-preview54)
- Restores the vibration reduction icon beside the focal length on Custom DISP horizon pages. Other information controls the icon. [Camera verification record](custom-disp.md#v010-preview54)

### v0.1.0-preview.44

- 调整 ISO 或曝光补偿时保留焦距显示。
- Keeps focal length visible while adjusting ISO or exposure compensation.

### v0.1.0-preview.9

- 首次在照片取景中显示镜头报告的焦距。后屏可按自定义 DISP 预设开关，电子取景器沿用原厂文字样式。
- Added lens-reported focal length to photo live view. Each Custom DISP preset can control it on the rear screen, and the EVF uses the native text style.
