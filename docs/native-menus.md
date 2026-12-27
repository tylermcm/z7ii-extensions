# 扩展菜单的位置与编号 / Native menu locations and codes

简体中文 | [English](#english)

扩展项按尼康自己的归类方式放进照片拍摄、自定义设定、视频拍摄、播放和设定菜单，位于相关原厂项目旁边。自定义设定中的扩展项带有原厂样式的字母编号图片，排在其后的原厂项目顺延编号，组标题和页眉显示对应的字母和编号。

## 各菜单中的位置

| 菜单 | 位置 | 扩展项 |
| --- | --- | --- |
| 照片拍摄 | AF 区域模式之后 | 自定义宽区域 AF、增强人脸识别 |
| 照片拍摄 | 焦距变化拍摄（Focus shift shooting）之后 | 像素变化拍摄、自动拍摄 |
| 照片拍摄 | 静音拍摄之后（末尾） | 3D LUT 等其他照片扩展项 |
| 视频拍摄 | 视频品质之后 | 提升视频码率 |
| 视频拍摄 | 视频文件类型之后 | RAW 视频录制、视频慢门 (M) |
| 视频拍摄 | 末尾 | 简易曝光补偿显示 |
| 播放 | 双格式记录播放插槽（Dual-format recording PB slot）之后 | 筛选的播放条件 |
| 播放 | 旋转至竖直方向之后 | 旋转至倒置方向 |
| 设定 | 顶部 | 播放时保持 LCD 显示、菜单中保持 LCD 显示、安卓互传、优雅动画 |
| 设定 | 限制显示屏模式选择（Limit monitor mode selection）之后 | 自动旋转信息显示 |
| 设定 | 蜂鸣音选项之后 | 静音拍摄快门声音 |
| 设定 | 连接到 PC 之后 | FTP 上传、浏览器相册、Wi-Fi 设置 |
| 设定 | 电池信息之后 | 电量百分比显示、控制面板电量显示 |
| 设定 | 保存/载入菜单设定（Save/load menu settings）之后 | 屏幕截图 |
| 设定 | 末尾 | 自定义固件版本、导出日志 |

自定义设定中的编号如下。

| 编号 | 项目 | 说明 |
| --- | --- | --- |
| a13、a14 | 陷阱对焦、遮挡后找回主体 | 扩展项 |
| d3 | 预拍摄 | 扩展项 |
| d4 至 d13 | 原厂 d3 至 d12 | 顺延一位，取景网格显示为 d13 |
| d14 | 水平仪样式 | 扩展项 |
| d15、d16 | 原厂 d13、d14 | 顺延两位 |
| d17、d18 | 照片拍摄加亮显示、构图辅助 | 扩展项 |
| d19、d20 | 自定义 LCD 拍摄显示、自定义 EVF 拍摄显示 | 扩展项 |
| f13 | 双击 ISO 快捷切换 | 扩展项 |

「曝光图表」和「焦距显示」位于 d19 的列表末尾。当前宿主不支持的项目会隐藏，不占用行和编号。

与原厂项目相同，自定义设定中的扩展项改为非默认值后，编号旁显示星号。「自定义设定菜单 → 重设自定义设定 → 是」会一并重设这些扩展项，并清除 f2 按键上的扩展功能。其他菜单中的扩展项保持不变。

## 添加一行

1. 照常在 `z72_feature` 中提供 `setup`，并在 `extensions/build_modules.py` 中登记功能。构建时会生成 `Z72_ID_<功能名>`。
2. 在 `extensions/sdk/menu/menu_placement.c` 的 `placements[]` 中加一项：`P(功能名, 菜单, 锚点, 顺序)`。功能名省略 `z72_` 前缀。
   - 菜单为 `SETUP`、`PHOTO`、`MOVIE`、`PLAYBACK`、`A`、`D` 或 `F`。`DISP`（d19 的列表）的两个位置已用完，不能再添加。
   - 锚点是上一行原厂项目的标签 ID。`0` 表示第一行之前，`Z72_ANCHOR_END` 表示最后一行之后，在自定义设定中指该组的首尾。
   - 多个扩展项使用同一锚点时，按顺序值从小到大排列。
3. 自定义设定中的扩展项还应提供 `setup->changed`（非默认值时返回非零，用于星号）和 `reset_custom`（重设自定义设定时依次执行快照、应用、恢复和提交）。
4. `setup->visible` 返回零时，本次开机隐藏该行。
5. 在 `tests/test_menu_placement.py` 的 `SHIPPED_*` 表中加入新行的位置，再运行该测试和 `tests/test_native_options.py`。新图片会占用下述图片表空间。

没有写入 `placements[]` 的功能，以及锚点缺失或重复时，沿用 `setup->group` 指定的固定位置。编号由最终位置计算，无需手写。

### 编号图片

a1 至 a14、d1 至 d14 和 f13 至 f20 直接使用原厂图片。a15 至 a29、d15 至 d29 由模块在相机上用原厂数字图片合成。每个编号首次显示时才占用图片表的一个位置，并保留到关机。

C 1.70 的菜单图片表原有 5604 项。超过 5683 项时，实时取景可能停住，因此最多增加 79 张图片。模块在启动时先放入功能图片，再为编号和数值图片分配剩余位置，总数不会超过此限制。

## 已知限制

- 自定义设定中的扩展项，以及 d19 列表中的「曝光图表」和「焦距显示」，不能加入[我的菜单](my-menu.md)。
- 「我的菜单」中的原厂自定义设定项目仍显示原厂编号。
- 扩展项第一页以下的子页面使用设定菜单样式的标题，不显示编号。
- 图片表位置用完后，部分数值显示为短文字，编号旁的星号可能不更新。
- 原厂菜单表与 C 1.70 不符，或剩余位置不足以显示全部编号时，扩展项退回照片拍摄和设定菜单中的固定位置。
- 扩展编号最大为 a29、d29 和 f20。
- 重设时若有设置无法写入存储卡，模块会恢复之前的扩展设置，确认页保持打开，原厂重设也不执行。
- 主处理器模块约多占用 0.5 MB 内存。

## English

Extension rows now sit in the Photo Shooting, Custom Settings, Movie Shooting, Playback, and Setup menus next to the Nikon items they relate to. Rows in Custom Settings carry item codes drawn like Nikon's. Nikon items below them move to the next number, and group titles and page headers show the matching letter and code.

### Where each row is

| Menu | Position | Extension rows |
| --- | --- | --- |
| Photo Shooting | After AF-area mode | Custom wide-area AF, Enhanced face detection |
| Photo Shooting | After Focus shift shooting | Pixel shift shooting, Auto capture |
| Photo Shooting | After Silent photography (end) | 3D LUT and all other photo extensions |
| Movie Shooting | After Movie quality | Increase video bitrate |
| Movie Shooting | After Movie file type | RAW video recording, Extended shutter speeds (mode M) |
| Movie Shooting | End | Simple exposure comp display |
| Playback | After Dual-format recording PB slot | Filtered playback criteria |
| Playback | After Rotate tall | Rotate inverted |
| Setup | Top | Keep playback on LCD, Keep menus on LCD, Android transfer, Elegant animation |
| Setup | After Limit monitor mode selection | Auto rotate info |
| Setup | After Beep options | Silent shutter sound |
| Setup | After Connect to PC | FTP upload, Browser gallery, Wi-Fi settings |
| Setup | After Battery info | Battery percentage display, Control panel battery % |
| Setup | After Save/load menu settings | Screen capture |
| Setup | End | Custom firmware version, Export log |

Custom Settings uses these codes.

| Code | Item | Type |
| --- | --- | --- |
| a13, a14 | Trap focus, Reacquire after occlusion | Extension |
| d3 | Pre-capture | Extension |
| d4 to d13 | Nikon's d3 to d12 | Moved down by one. Framing grid display is d13 |
| d14 | Virtual horizon style | Extension |
| d15, d16 | Nikon's d13, d14 | Moved down by two |
| d17, d18 | Photo shooting highlights, Composition reference | Extension |
| d19, d20 | Custom monitor shooting display, Custom viewfinder shooting display | Extension |
| f13 | Double-press ISO shortcut | Extension |

**Exposure graph** and **Focal length display** are at the end of the d19 list. A row that the current host does not support is hidden and takes no code.

As with Nikon's items, an asterisk appears beside the code when an extension row in Custom Settings differs from its default. **Custom Settings Menu → Reset custom settings → Yes** also resets these rows and clears extension functions from the f2 buttons. Extension rows in the other menus keep their settings.

### Adding a row

1. Provide `setup` in the `z72_feature` as usual and list the feature in `extensions/build_modules.py`. The build creates `Z72_ID_<feature name>`.
2. Add one entry to `placements[]` in `extensions/sdk/menu/menu_placement.c`: `P(feature, host, anchor, order)`. Leave the `z72_` prefix out of the feature name.
   - The host is `SETUP`, `PHOTO`, `MOVIE`, `PLAYBACK`, `A`, `D`, or `F`. The two places in `DISP`, the d19 list, are in use, so it takes no more rows.
   - The anchor is the label ID of the Nikon row above. `0` means before the first row and `Z72_ANCHOR_END` after the last, counted within the group in Custom Settings.
   - Rows that share an anchor are sorted by order, lowest first.
3. Rows in Custom Settings should also provide `setup->changed` (nonzero when the setting differs from its default, for the asterisk) and `reset_custom` (snapshot, apply, restore, and commit steps for Reset custom settings).
4. When `setup->visible` returns zero, the row is hidden until the next power-on.
5. Add the new row to the `SHIPPED_*` tables in `tests/test_menu_placement.py`, then run that test and `tests/test_native_options.py`. New pictures take places in the picture table described below.

A feature without an entry in `placements[]`, or whose anchor is missing or found twice, keeps the fixed slot of its `setup->group`. Codes follow from the final position and are never written by hand.

#### Code pictures

Codes a1 to a14, d1 to d14, and f13 to f20 use the camera's own pictures. The module composes a15 to a29 and d15 to d29 on the camera from Nikon's digit pictures. A composed code takes a place in the picture table when it is first shown and keeps it until power-off.

The C 1.70 menu picture table holds 5604 entries. Above 5683 entries live view can freeze, so at most 79 pictures can be added. At startup the module places the feature pictures first, then shares the remaining places between codes and value pictures. The total never exceeds this limit.

### Known limits

- Extension rows in Custom Settings, and **Exposure graph** and **Focal length display** in the d19 list, cannot be added to [My Menu](my-menu.md#english).
- Nikon's Custom Settings items in My Menu keep Nikon's own codes.
- Pages below the first page of an extension use a Setup-style title without a code.
- Once the picture table places are used up, some values appear as short text and the asterisk beside a code can be out of date.
- If Nikon's menu tables do not match C 1.70, or too few places remain for all codes, the rows return to fixed slots in the Photo Shooting and Setup menus.
- Extension codes end at a29, d29, and f20.
- If a setting cannot be saved to the card during a reset, the module restores the previous extension settings, the confirmation page stays open, and Nikon's reset is not run.
- The main module uses about 0.5 MB more memory.
