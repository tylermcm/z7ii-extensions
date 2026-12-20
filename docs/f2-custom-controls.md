# 照片 f2 按钮自定义

v0.38.0 在照片模式的「自定义设定菜单 → f2 自定义控制」中加入上、下、左、右四个方向按钮和 OK 按钮。右侧图块显示每个按键的当前分配，左侧机身示意图用黄色标出所选按键的位置。播放键、释放模式键和删除键从 v0.33.0 起已可分配。

## 使用方法

1. 在照片 f2 总览选中一颗按键，按 OK 打开分配页。
2. 在「按下」中可以选择 AF-ON、曝光锁定或播放等功能。在「按住转拨盘」中可以选择白平衡、对焦模式／AF 区域模式等功能。每颗按键单独保存一项分配。
3. 按 OK 保存并返回 f2 总览，焦点停在刚设置的按键。缩放、评级和同步释放会先打开参数页，确认参数后返回总览。取消保留原分配。
4. 照片取景中按下按键，或按住按键转动拨盘，执行对应功能。镜头和拍摄状态仍决定原厂功能何时可用。

新增按键默认执行原厂动作。选「原厂功能」可恢复默认，选「无」可取消该键在适用拍摄场景中的动作。方向按钮和 OK 的自定义只在照片取景中生效，菜单和回放仍可使用它们导航。若为删除键分配「保护」或「评级」，回放时该键执行所选功能。

新增按键也支持 AF 区域快捷切换和构图辅助。Fn1、Fn2 等支持「释放模式」分配，也可使用各自列表中的「播放」选项。 [AF 区域快捷切换](af-area-shortcut.md) · [构图辅助](composition-reference.md)

Fn1、Fn2、AF-ON、辅助选择器中央、录像键、四个方向按钮和 OK 可在「按下」中分配「屏幕截图」。 [屏幕截图](screen-capture.md)

按键分配保存在实际加载主模块的卡上。方向按钮和 OK 的原厂功能分配使用 `NAVKEYS.CFG`，播放键、释放模式键和删除键的原厂功能分配使用 `FNKEYS.CFG`，播放和释放模式快捷分配使用 `F2KEYS.CFG`。已有分配可以继续使用。

从 v0.33.1 起，保留照片 f2 按键分配时，也可以在实时取景后开启并保存[视频慢门](movie-slow-shutter.md#v0331)。

## 实机照片

v0.38.0 的 Z 7 II 实机截图。两张图分别选中 OK 和上方向按钮，右侧显示完整的按键总览，左侧高亮相应的机身位置。

| OK 按钮 / OK button | 方向按钮（上） / Up button |
| --- | --- |
| ![照片 f2 总览选中 OK 按钮](images/z7ii-f2-controls-ok-zh-cn.png) | ![照片 f2 总览选中方向按钮（上）](images/z7ii-f2-controls-up-zh-cn.png) |

2026-12-10，用户确认 R8 在 Z 7 II 实机上通过。照片显示释放模式键已分配「播放」，以及同一分配页中的原厂选项和「按住转拨盘」分组。

![照片 f2 总览选中释放模式键，机背上对应的位置以黄色高亮](images/z7ii-f2-controls-overview-zh-cn.png)

![释放模式按钮分配页选中播放，下方为按住转拨盘分组](images/z7ii-f2-controls-assignment-zh-cn.png)

## English

v0.38.0 adds the four multi-selector directions and the OK button to **Custom Settings Menu → f2 Custom controls** in photo mode. The tiles show each button's current assignment, and the camera diagram highlights the selected control in yellow. The playback, release mode, and delete buttons have been assignable since v0.33.0.

1. Select a button and press **OK** to open its assignment page. The **Press** and **Hold + turn command dials** sections contain the original Fn1/Fn2 options. Each button stores one assignment.
2. Press **OK** to save and return to the f2 overview with the same button selected. Zoom, rating, and synchronized release open an options page first. Confirm the parameter to save or go back to keep the current assignment.
3. Use **Default function** to restore the button's original behavior. Multi-selector and OK assignments apply in photo live view. These controls continue to navigate menus and playback.

The added buttons also support AF-area shortcuts and Composition reference. [AF-area shortcuts](af-area-shortcut.md) · [Composition reference](composition-reference.md#english)

Fn1, Fn2, AF-ON, the sub-selector center, the movie-record button, the four multi-selector directions, and OK can be assigned **Screen capture** under **Press**. [Screen capture](screen-capture.md#english)

Assignments are saved on the card that loaded the module. Native assignments for the multi-selector and OK use `NAVKEYS.CFG`. Native assignments for the playback, release mode, and delete buttons use `FNKEYS.CFG`. Playback and release mode shortcuts use `F2KEYS.CFG`. Existing assignments carry over. [On-camera screenshots](#实机照片)

Starting with v0.33.1, you can keep your photo f2 assignments and turn on [Extended shutter speeds (mode M)](movie-slow-shutter.md#v0331) after entering live view.

## 版本更新 / Version history

### v0.38.0

- 上、下、左、右和 OK 可分别分配「按下」或「按住转拨盘」的功能。自定义在照片取景时生效。 [实机截图](#实机照片)
- The four multi-selector directions and OK can each be assigned a Press or Hold + turn command dials function for photo live view. [On-camera screenshots](#实机照片)

### v0.34.0

- 在照片 f2 的「按下」选项中增加[屏幕截图](screen-capture.md#v0340)。
- Added [Screen capture](screen-capture.md#v0340) to the Press options in photo f2 Custom controls.

### v0.33.1

- 修复照片 f2 按键分配与取景中开启视频慢门的冲突。 [视频慢门](movie-slow-shutter.md#v0331)
- Fixed a conflict between photo f2 assignments and enabling extended shutter speeds during live view. [Extended shutter speeds](movie-slow-shutter.md#v0331)

### v0.33.0

- 新增播放键、释放模式键和删除键的分配。原厂选项按「按下」和「按住转拨盘」分组，保存后返回总览。
- Added assignments for the playback, release mode, and delete buttons. Stock options are grouped under Press and Hold + turn command dials, and saving returns to the overview.
