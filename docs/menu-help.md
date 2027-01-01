# 菜单帮助与数值显示 / Menu help and values

简体中文 | [English](#english)

## 机内帮助

在照片拍摄、视频拍摄、回放、自定义设定或设定菜单中选中带 `?` 图标的扩展项，按机身的 `?` 键打开帮助。用上下方向键滚动正文。帮助支持简体中文、繁体中文和英文，其他菜单语言显示英文帮助。

v0.49.0 扩展了帮助覆盖范围，包括照片拍摄菜单的「日期水印」「皮肤柔和」和「C 连拍」、视频拍摄菜单的「RAW 视频录制」、回放菜单的「筛选的播放」及设定菜单的「功能开关」。[自动拍摄](auto-capture.md)页面中的八行也都有帮助。自定义设定菜单中的[陷阱对焦](trap-focus.md)、[预拍摄](jpeg-pre-capture.md)和[构图辅助](composition-reference.md)等扩展项也有帮助。帮助注明功能的使用条件，例如日期水印开启后会把连拍切为单张。 [功能互斥与连拍限制](feature-compatibility.md)

在 **设定菜单 → 操作改进** 中，选中子项也可按 `?` 查看说明。

[机内合成](pixel-shift.md#机内合成)的「输出格式」页中，每种格式都有单独的帮助。

v0.49.0 补齐了简体和繁体中文帮助用到的缺字，日语、韩语等界面的英文帮助使用完整的拉丁字库。修正版已通过 Z 7 II 实机验证。本地用原厂字形查找检查了 48 个主菜单和 15 个子菜单帮助页。

## 菜单右侧数值

预拍摄时间、像素变化拍摄的张数和间隔、构图辅助的不透明度、自定义 DISP 的网格和静音快门声音的音量等，会用原厂样式的图片显示当前值。预拍摄子菜单中的 `1.0 s` 在右侧显示为 `1s`。选择页仍显示完整选项名称。

| 右侧显示 | 含义 |
| --- | --- |
| `SW1` | 仅半按快门 |
| `AFON` | 仅按 AF-ON |
| `ANY` | 半按快门或按 AF-ON |
| `AUTO` | 陷阱对焦持续检测 |
| `RAW+J` | RAW＋JPEG |

有对应的原厂图片时直接复用。合成图片不可用时，对应数值会回退到短文字。全部功能开启时，一次开机最多显示 7 种合成图片，包括 `32`（N-Log 文件分段和像素偏移拍摄张数）。 [图片表的位置](native-menu-placement.md#upstream-v0490-merge-2027-01-01)

v0.36.0 的 R2 测试包已在 Z 7 II C 1.70 上验证繁体帮助的显示和滚动，以及取景时从 i 菜单切换 AF 区域的操作。

## English

### On-camera help

In the Photo Shooting, Video Recording, Playback, Custom Settings, or Setup menu, highlight an extension row showing a `?` icon and press the camera’s `?` button. Use the up and down controls to scroll. Help is available in Simplified Chinese, Traditional Chinese, and English. Other menu languages show English help.

v0.49.0 extends help to entries including **Date stamp**, **Skin softening**, **C-series bursts**, **RAW video recording**, **Filtered playback**, and **Feature modules**. All eight rows on the [Auto capture](auto-capture.md#english) page have help too. Extension rows in the Custom Settings Menu, such as [Trap focus](trap-focus.md#english), [Pre-capture](jpeg-pre-capture.md), and [Composition reference](composition-reference.md#english), also have help. Help also explains what each feature requires. For example, enabling Date stamp switches continuous release to single frame. [Feature compatibility and burst limits](feature-compatibility.md#english)

Under **Setup Menu → Operation improvements**, highlight an option and press `?` to read its help.

On the **Output format** page of [In-camera merge](pixel-shift.md#in-camera-merge), each format has its own help.

v0.49.0 fills in missing glyphs in Simplified and Traditional Chinese help. English help uses a complete Latin font in Japanese, Korean, and other menu languages. The revised build passed on-camera testing on a Z 7 II. Offline checks used the camera’s font lookup on 48 main-menu and 15 submenu help pages.

### Menu values

Menu rows show the current pre-capture time, pixel-shift shot count and interval, composition-reference opacity, custom DISP grid, or silent shutter sound volume using Nikon-style pictures. The pre-capture choice `1.0 s` appears as `1s` in the value column. The choice pages show the full option names.

| Value | Meaning |
| --- | --- |
| `SW1` | Shutter half-press only |
| `AFON` | AF-ON only |
| `ANY` | Shutter half-press or AF-ON |
| `AUTO` | Continuous detection in Trap focus |
| `RAW+J` | RAW+JPEG |

The module reuses the camera’s pictures where available. If a composed picture is unavailable, the value falls back to short text. With every feature on, up to seven different composed pictures can be shown between power-on and power-off, including `32` (N-Log file splitting and the number of Pixel shift shots). [Places in the picture table](native-menu-placement.md#upstream-v0490-merge-2027-01-01)

The v0.36.0 R2 test build verified Traditional Chinese help display and scrolling, and switching AF areas from the live-view i menu on a Z 7 II running C 1.70.

## How it works / 实现方式

A stock menu row is seven words. Word 1 is the label ID of its help text and word 2 the label ID of the help title; `0xffff` means no help. When Nikon opens the help page (kind 2, page 6), it copies both words from the highlighted row and draws them itself. Every stock row with help also has event `0x27f`, routed to that page, just before the `0x31a` end of its event map; rows without help lack it. On top-level lists the ? key first goes through event `0x252` and the application task, but the page opens only through the row's own `0x27f` entry. Module rows copy the event map of a stock row without help, so `extensions/sdk/menu/menu_help.h` restores `0x252`, adds `0x27f` before the end marker, and only then sets the two words, after checking that Nikon's own maps still hold these routes and that the label table still covers both labels. Host lists keep `Z72_HELP_EXTRA_EVENTS` spare entries per event map for it.

原厂菜单行由七个字组成。第 1 字是帮助正文的标签 ID，第 2 字是帮助标题的标签 ID，`0xffff` 表示没有帮助。尼康打开帮助页（类型 2、页面 6）时，从当前选中的行复制这两个字并自行绘制。每个带帮助的原厂菜单行在事件表末尾 `0x31a` 之前都有指向该页的事件 `0x27f`，没有帮助的行则没有。在顶层列表中，? 键先经事件 `0x252` 交给应用任务，但帮助页只通过该行自身的 `0x27f` 打开。扩展菜单行复制的是没有帮助的原厂行的事件表，因此 `extensions/sdk/menu/menu_help.h` 先确认原厂事件表仍包含这些路由、标签表也覆盖这两个标签，再恢复 `0x252`，在结束标记前添加 `0x27f`，最后设置这两个字。宿主列表为每个事件表预留 `Z72_HELP_EXTRA_EVENTS` 个空位。

To give a feature's root row help, add one more label with explicit line breaks and set `.help` in `z72_feature_setup` to its offset within the feature's label block (setup labels, then resource labels). The row's own label becomes the title, and the help label gets Nikon's help text style. Since v0.49.0 the three texts can also go straight into `help_text[3]` (English, Simplified and Traditional Chinese). Use only one of the two: `help_text` comes first. Rows on a feature's own pages can call `z72_menu_row_help()`; mark those help labels `Z72_LABEL_STYLE_HELP` in `label_styles`. Keep lines within about 37 Latin characters or 16 Chinese characters, like the stock help texts, and use only characters present in the stock fonts.

要为功能的根菜单行添加帮助，增加一条带换行的标签，并在 `z72_feature_setup` 中把 `.help` 设为该标签在功能标签块（设定标签在前，资源标签在后）中的偏移。菜单行自身的标签作为帮助标题，帮助标签使用原厂帮助正文样式。从 v0.49.0 起，也可以把英文、简体和繁体三段文字直接写入 `help_text[3]`。两种方式只用一种，同时设置时以 `help_text` 为准。功能自有页面中的菜单行可调用 `z72_menu_row_help()`，并在 `label_styles` 中把这些帮助标签标为 `Z72_LABEL_STYLE_HELP`。每行不超过约 37 个拉丁字符或 16 个汉字，与原厂帮助一致，且只使用原厂字库中已有的字符。

`tests/test_menu_help.py` checks the route helper on the host and checks the photo extensions' help texts for line width and all three languages.

`tests/test_menu_help.py` 在电脑上检查路由辅助函数，并检查照片扩展帮助文字的行宽及三种语言。

## 版本更新 / Version history

### v0.36.0

- 陷阱对焦、预拍摄、像素变化拍摄、构图辅助和星光视图新增机内帮助。按 `?` 可查看说明，支持简体中文、繁体中文和英文。
- Press `?` to view on-camera help for Trap focus, Pre-capture, Pixel shift shooting, Composition reference, and Starlight view in Simplified Chinese, Traditional Chinese, or English.
- 预拍摄、陷阱对焦和像素变化拍摄等菜单的右侧数值改用原厂样式的图片。图片不可用时显示简短文字。
- Menu values for Pre-capture, Trap focus, Pixel shift shooting, and other settings now use Nikon-style images. Short text appears when an image is unavailable.
