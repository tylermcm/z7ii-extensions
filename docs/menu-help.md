# 菜单帮助与数值显示 / Menu help and values

简体中文 | [English](#english)

## 机内帮助

在任一菜单中选中带 `?` 图标的扩展项目，按机身的 `?` 键打开原厂帮助页（与原厂菜单行相同）。没有帮助的菜单行保持原厂行为。用上下方向键滚动正文。帮助支持简体中文、繁体中文和英文，其他菜单语言显示英文帮助。

支持帮助的项目有[自动拍摄](auto-capture.md)（全部八个菜单行及其选项页）、[陷阱对焦](trap-focus.md)、[预拍摄](jpeg-pre-capture.md)、[像素变化拍摄](pixel-shift.md)、[构图辅助](composition-reference.md)和[星光视图](starlight-view.md)。

本分支中这些项目的位置：自动拍摄、像素变化拍摄和星光视图在照片拍摄菜单；陷阱对焦在自定义设定 a；预拍摄和构图辅助在自定义设定 d（见 [native-menu-placement.md](native-menu-placement.md)）。

源自其他尼康相机的功能（自动拍摄、预拍摄、像素变化拍摄、星光视图）的帮助涵盖与尼康相应说明相同的要点，内容按其在 Z 7II 上的实际行为编写。

## 菜单右侧数值

预拍摄时间、像素变化拍摄的张数和间隔、构图辅助的不透明度、自定义 DISP 的网格和静音快门声音的音量等，会用原厂样式的图片显示当前值。预拍摄子菜单中的 `1.0 s` 在右侧显示为 `1s`。选择页仍显示完整选项名称。

| 右侧显示 | 含义 |
| --- | --- |
| `SW1` | 仅半按快门 |
| `AFON` | 仅按 AF-ON |
| `ANY` | 半按快门或按 AF-ON |
| `AUTO` | 陷阱对焦持续检测 |
| `RAW+J` | RAW＋JPEG |

有对应的原厂图片时直接复用。合成图片不可用时，对应数值会回退到短文字。

在 Z 7 II C 1.70 上，R2 实机确认了繁体帮助的显示和滚动，以及取景时从 i 菜单切换 AF 区域的操作。

## English

### On-camera help

In any menu, highlight an extension row showing a `?` icon and press the camera’s `?` button to open Nikon's own help page for it, the same page the stock rows use. Rows without help keep the stock behavior. Use the up and down controls to scroll. Help is available in Simplified Chinese, Traditional Chinese, and English. Other menu languages show English help.

Help is available for [Auto capture](auto-capture.md#english) (all eight rows and their choice pages), [Trap focus](trap-focus.md#english), [Pre-capture](jpeg-pre-capture.md), [Pixel shift shooting](pixel-shift.md#english), [Composition reference](composition-reference.md#english), and [Starlight view](starlight-view.md#english).

In this fork, Auto capture, Pixel shift shooting and Starlight view are in the Photo Shooting Menu; Trap focus is in Custom Settings a; Pre-capture and Composition reference are in Custom Settings d (see [native-menu-placement.md](native-menu-placement.md)).

Help for features that come from other Nikon cameras (auto capture, pre-capture, pixel shift shooting, starlight view) covers the same points as Nikon's help for those cameras, written for how the feature works on the Z 7II.

### Menu values

Menu rows show the current pre-capture time, pixel-shift shot count and interval, composition-reference opacity, custom DISP grid, or silent shutter sound volume using Nikon-style pictures. The pre-capture choice `1.0 s` appears as `1s` in the value column. The choice pages show the full option names.

| Value | Meaning |
| --- | --- |
| `SW1` | Shutter half-press only |
| `AFON` | AF-ON only |
| `ANY` | Shutter half-press or AF-ON |
| `AUTO` | Continuous detection in Trap focus |
| `RAW+J` | RAW+JPEG |

The module reuses the camera’s pictures where available. If a composed picture is unavailable, the value falls back to short text.

Traditional Chinese help display and scrolling, as well as switching AF areas from the live-view i menu, were verified on a Z 7 II running C 1.70 with the R2 test build.

## How it works / 实现方式

A stock menu row is seven words. Word 1 is the label ID of its help text and word 2 the label ID of the help title; `0xffff` means no help. When Nikon opens the help page (kind 2, page 6), it copies both words from the highlighted row and draws them itself. Every stock row with help also has event `0x27f`, routed to that page, just before the `0x31a` end of its event map; rows without help lack it. On the Setup and Photo lists the ? key first goes through event `0x252` and the application task, but the page opens only through the row's own `0x27f` entry; the Movie template already routes `0x27f` directly. Module rows copy the event map of a stock row without help, so `z72_menu_root_help()` in `extensions/sdk/menu/menu_help.h` first checks that Nikon's own maps still hold these routes and that both label IDs are below the native label limit, then `z72_menu_help_bind()` restores `0x252`, adds `0x27f` before the end marker, and only then sets the two words. A map that cannot open the page keeps no help. Host lists keep one spare entry per event map for it.

原厂菜单行由七个字组成。第 1 字是帮助正文的标签 ID，第 2 字是帮助标题的标签 ID，`0xffff` 表示没有帮助。尼康打开帮助页（类型 2、页面 6）时，从当前选中的行复制这两个字并自行绘制。每个带帮助的原厂菜单行在事件表末尾 `0x31a` 之前都有指向该页的事件 `0x27f`，没有帮助的行则没有。在设定和照片列表中，? 键先经事件 `0x252` 交给应用任务，但帮助页只通过该行自身的 `0x27f` 打开；视频模板本身已直接包含 `0x27f`。扩展菜单行复制的是没有帮助的原厂行的事件表，因此 `extensions/sdk/menu/menu_help.h` 中的 `z72_menu_root_help()` 先确认原厂事件表仍包含这些路由、两个标签 ID 都低于原厂标签上限，再由 `z72_menu_help_bind()` 恢复 `0x252`、在结束标记前添加 `0x27f`，最后才设置这两个字。无法打开帮助页的事件表不显示帮助。宿主列表为每个事件表预留一个空位。

To give a feature's root row help, add one more label with explicit line breaks and set `.help` in `z72_feature_setup` to its offset within the feature's label block (setup labels, then resource labels). The row's own label becomes the title, and the help label gets Nikon's help text style. Rows on a feature's own pages bind their help with `z72_menu_help_bind()`; mark those help labels `Z72_LABEL_STYLE_HELP` in `label_styles`. Keep lines within about 37 Latin characters or 16 Chinese characters, like the stock help texts, and use only characters present in the stock fonts.

要为功能的根菜单行添加帮助，增加一条带换行的标签，并在 `z72_feature_setup` 中把 `.help` 设为该标签在功能标签块（设定标签在前，资源标签在后）中的偏移。菜单行自身的标签作为帮助标题，帮助标签使用原厂帮助正文样式。功能自有页面中的菜单行用 `z72_menu_help_bind()` 绑定帮助，并在 `label_styles` 中把这些帮助标签标为 `Z72_LABEL_STYLE_HELP`。每行不超过约 37 个拉丁字符或 16 个汉字，与原厂帮助一致，且只使用原厂字库中已有的字符。

`tests/test_menu_help.py` checks the route helper on the host and checks every help text for line width and all three languages.

`tests/test_menu_help.py` 在电脑上检查路由辅助函数，并检查每条帮助的行宽及三种语言。

## 版本更新 / Version history

### v0.36.0

- 陷阱对焦、预拍摄、像素变化拍摄、构图辅助和星光视图新增机内帮助。按 `?` 可查看说明，支持简体中文、繁体中文和英文。
- Press `?` to view on-camera help for Trap focus, Pre-capture, Pixel shift shooting, Composition reference, and Starlight view in Simplified Chinese, Traditional Chinese, or English.
- 预拍摄、陷阱对焦和像素变化拍摄等菜单的右侧数值改用原厂样式的图片。图片不可用时显示简短文字。
- Menu values for Pre-capture, Trap focus, Pixel shift shooting, and other settings now use Nikon-style images. Short text appears when an image is unavailable.
