# 照片 f2 按钮自定义

v0.33.0 在照片模式的「自定义设定菜单 → f2 自定义控制」中加入播放键、释放模式键和删除键。右侧图块显示按键和当前分配。移动焦点时，左侧切换到相应的机身示意图，并以黄色标出所选按键的位置。

## 使用方法

1. 在照片 f2 总览选中一颗按键，按 OK 打开分配页。
2. 在「按下」中可以选择 AF-ON、曝光锁定或播放等功能。在「按住转拨盘」中可以选择白平衡、对焦模式／AF 区域模式等功能。每颗按键单独保存一项分配。
3. 按 OK 保存并返回 f2 总览，焦点停在刚设置的按键。缩放、评级和同步释放会先打开参数页，确认参数后返回总览。取消保留原分配。
4. 照片取景中按下按键，或按住按键转动拨盘，执行对应功能。镜头和拍摄状态仍决定原厂功能何时可用。

三颗键默认各自执行原厂动作。选「原厂功能」可恢复默认，选「无」可取消该键在适用拍摄场景中的动作。若为删除键分配「保护」或「评级」，回放时该键执行所选功能。

[AF 区域快捷切换](af-area-shortcut.md)和[构图辅助](composition-reference.md)也支持这三颗键。Fn1、Fn2 等支持「释放模式」分配，也可使用各自列表中的「播放」选项。

Fn1、Fn2、AF-ON、辅助选择器中央和录像键可在「按下」中分配「屏幕截图」。按 OK 保存后返回 f2 总览。 [屏幕截图](screen-capture.md)

按键分配保存在实际加载主模块的卡上的 `EXTENSIONS/`。原厂功能分配使用 `FNKEYS.CFG`，播放和释放模式快捷分配使用 `F2KEYS.CFG`。已有分配可以继续使用。

从 v0.33.1 起，保留照片 f2 按键分配时，也可以在实时取景后开启并保存[视频慢门](movie-slow-shutter.md#v0331)。

## 实机照片

2026-12-10，用户确认 R8 在 Z 7 II 实机上通过。照片显示释放模式键已分配「播放」，以及同一分配页中的原厂选项和「按住转拨盘」分组。

![照片 f2 总览选中释放模式键，机背上对应的位置以黄色高亮](images/z7ii-f2-controls-overview-zh-cn.png)

![释放模式按钮分配页选中播放，下方为按住转拨盘分组](images/z7ii-f2-controls-assignment-zh-cn.png)

## English

v0.33.0 adds the playback, release mode, and delete buttons to **Custom Settings Menu → f2 Custom controls** in photo mode. The tile on the right shows the current assignment, and the camera diagram highlights the selected button in yellow.

1. Select a button and press **OK** to open its assignment page. The **Press** and **Hold + turn command dials** sections contain the original Fn1/Fn2 options. Each button stores one assignment.
2. Press **OK** to save and return to the f2 overview with the same button selected. Zoom, rating, and synchronized release open an options page first. Confirm the parameter to save or go back to keep the current assignment.
3. Use **Default function** to restore the button's original behavior. The three buttons also support [AF-area shortcuts](af-area-shortcut.md) and [Composition reference](composition-reference.md#english).

Fn1, Fn2, AF-ON, the sub-selector center, and the movie-record button can be assigned **Screen capture** under **Press**. Press **OK** to save and return to the f2 overview. [Screen capture](screen-capture.md#english)

Assignments are saved on the card that loaded the module, under `EXTENSIONS/`. Stock Fn assignments use `FNKEYS.CFG`, and the playback and release mode shortcuts use `F2KEYS.CFG`. Existing assignments carry over. The [on-camera photos](#实机照片) show the release mode button assigned to playback and the two groups in its assignment page.

Starting with v0.33.1, you can keep your photo f2 assignments and turn on [Extended shutter speeds (mode M)](movie-slow-shutter.md#v0331) after entering live view.
