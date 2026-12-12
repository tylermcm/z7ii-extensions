# Menu help (?) / 菜单帮助（?）

On the Nikon Z 7II C 1.70, press the help (?) button on a highlighted extension row to open Nikon's own help page for it, the same page the stock rows use. The help follows the camera language: English, Simplified Chinese, or Traditional Chinese; other languages show English. Rows without help keep the stock behavior.

在 Nikon Z 7II C 1.70 上，选中扩展菜单行后按帮助（?）按钮，即可打开原厂帮助页面，与原厂菜单行相同。帮助随相机语言切换为英文、简体中文或繁体中文，其他语言显示英文。没有帮助的菜单行保持原厂行为。

| Row / 菜单行 | Menu / 菜单 |
| --- | --- |
| Auto capture (all eight rows) / 自动拍摄（全部八行） | Photo Shooting Menu / 照片拍摄菜单 |
| Trap focus / 陷阱对焦 | Photo Shooting Menu / 照片拍摄菜单 |
| Pre-capture / 预拍摄 | Photo Shooting Menu / 照片拍摄菜单 |
| Pixel shift shooting / 像素变化拍摄 | Photo Shooting Menu / 照片拍摄菜单 |
| Composition reference / 构图辅助 | Photo Shooting Menu / 照片拍摄菜单 |
| Starlight view / 星光视图 | Photo Shooting Menu / 照片拍摄菜单 |

Help for features that come from other Nikon cameras (auto capture, pre-capture, pixel shift shooting, starlight view) covers the same points as Nikon's help for those cameras, written for how the feature works on the Z 7II.

源自其他尼康相机的功能（自动拍摄、预拍摄、像素变化拍摄、星光视图）的帮助涵盖与尼康相应说明相同的要点，内容按其在 Z 7II 上的实际行为编写。

## How it works / 实现方式

A stock menu row is seven words. Word 1 is the label ID of its help text and word 2 the label ID of the help title; `0xffff` means no help. When Nikon opens the help page (kind 2, page 6), it copies both words from the highlighted row and draws them itself. Every stock row with help also has event `0x27f`, routed to that page, just before the `0x31a` end of its event map; rows without help lack it. On top-level lists (Setup, Photo, Movie, Playback) the ? key first goes through event `0x252` and the application task, but the page opens only through the row's own `0x27f` entry. Module rows copy the event map of a stock row without help, so `extensions/sdk/menu/menu_help.h` sets the two words, restores `0x252`, and adds `0x27f` before the end marker, after checking that Nikon's own maps still hold these routes. Host lists keep one spare entry per event map for it.

原厂菜单行由七个字组成。第 1 字是帮助正文的标签 ID，第 2 字是帮助标题的标签 ID，`0xffff` 表示没有帮助。尼康打开帮助页（类型 2、页面 6）时，从当前选中的行复制这两个字并自行绘制。每个带帮助的原厂菜单行在事件表末尾 `0x31a` 之前都有指向该页的事件 `0x27f`，没有帮助的行则没有。在顶层列表（设定、照片、视频、播放）中，? 键先经事件 `0x252` 交给应用任务，但帮助页只通过该行自身的 `0x27f` 打开。扩展菜单行复制的是没有帮助的原厂行的事件表，因此 `extensions/sdk/menu/menu_help.h` 先确认原厂事件表仍包含这些路由，再设置这两个字、恢复 `0x252`，并在结束标记前添加 `0x27f`。宿主列表为每个事件表预留一个空位。

To give a feature's root row help, add one more label with explicit line breaks and set `.help` in `z72_feature_setup` to its offset within the feature's label block (setup labels, then resource labels). The row's own label becomes the title, and the help label gets Nikon's help text style. Rows on a feature's own pages can call `z72_menu_row_help()`; mark those help labels `Z72_LABEL_STYLE_HELP` in `label_styles`. Keep lines within about 37 Latin characters or 16 Chinese characters, like the stock help texts, and use only characters present in the stock fonts.

要为功能的根菜单行添加帮助，增加一条带换行的标签，并在 `z72_feature_setup` 中把 `.help` 设为该标签在功能标签块（设定标签在前，资源标签在后）中的偏移。菜单行自身的标签作为帮助标题，帮助标签使用原厂帮助正文样式。功能自有页面中的菜单行可调用 `z72_menu_row_help()`，并在 `label_styles` 中把这些帮助标签标为 `Z72_LABEL_STYLE_HELP`。每行不超过约 37 个拉丁字符或 16 个汉字，与原厂帮助一致，且只使用原厂字库中已有的字符。

`tests/test_menu_help.py` checks the route helper on the host and checks every help text for line width and all three languages.

`tests/test_menu_help.py` 在电脑上检查路由辅助函数，并检查每条帮助的行宽及三种语言。
