# AF-C 合焦反馈 / AF-C focus confirmation

在照片模式选择 **AF-C**，半按快门或按住 **AF-ON**。机身确认合焦时，对焦框或人眼框会使用 AF-S 的原厂绿色。失焦时，框恢复原色，连续自动对焦照常工作。

在「设定菜单 → 蜂鸣音选项」开启蜂鸣音后，合焦时会播放一次原厂提示音。持续合焦时保持安静，短暂失焦也不会连续响。音量和音调沿用机身设置。启用静音拍摄时，合焦只显示绿框。

从 v0.47.0 起，视频 AF-C 和 AF-F 在合焦时也可以显示绿框。合焦提示音用于照片拍摄。

## 对焦提示音 / Focus beep

自 v0.35.0 起，可在「设定菜单 → 蜂鸣音选项 → 对焦提示音」选择「仅 AF-S」「仅 AF-C」或「全部」。默认是「全部」。父菜单右侧用 `AF-S`、`AF-C` 或 `ALL` 显示当前档位。按 OK 保存到加载模块的卡，返回键可取消选择。

三档控制照片合焦提示音，沿用原厂蜂鸣开关、音量、音调和静音拍摄设定。AF-C 合焦绿框在三档均可显示。以下两张 Z 7II 实机截图显示父菜单和三档选择页。

![蜂鸣音选项中「对焦提示音」右侧显示 ALL](images/z7ii-focus-beep-options.png)

![对焦提示音选择页显示仅 AF-S、仅 AF-C 和全部](images/z7ii-focus-beep-modes.png)

## AF-C 仅响一次 / AF-C beep once

自 v0.39.0 起，「设定菜单 → 蜂鸣音选项 → AF-C 仅响一次」默认开启。持续半按快门或按住 AF-ON 时，首次合焦会响一次，随后重新合焦只更新对焦框。两个按键都松开后，再按任意一个即可在首次合焦时再响一次。

设为 OFF 后，同一次按住期间失焦再合焦时可以再次响。设置保存在加载模块的卡上。

![Z 7 II 蜂鸣音选项中「AF-C 仅响一次」显示 ON](images/z7ii-afc-beep-once.png)

## 实机照片 / On-camera photo

2026-12-10，Z 7II 实机验收通过。照片下方偏左的绿框是 AF-C 合焦时的对焦点。

![Z 7II 后屏显示 AF-C，取景画面下方偏左的对焦框变绿](images/afc-focus-feedback.png)

## English

Select **AF-C** in photo mode, then half-press the shutter button or hold **AF-ON**. When the camera confirms focus, the focus point or eye box turns the same green as in AF-S. The frame returns to its usual color when focus is lost, and continuous autofocus keeps running.

Enable the beep in **Setup Menu → Beep options** to hear the camera's focus-confirmation tone on acquisition. The tone stays quiet while focus holds and suppresses rapid repeats after a brief loss of focus. It follows the camera's volume and pitch settings. With **Silent photography** enabled, confirmation appears as a green frame.

Starting with v0.35.0, choose **AF-S only**, **AF-C only**, or **All** under **Setup Menu → Beep options → Focus beep**. The default is **All**. The parent menu shows `AF-S`, `AF-C`, or `ALL`. Press OK to save the setting on the module card, or go back to cancel. AF-C still shows the green focus frame in all three modes.

Verified on a Z 7II on December 10, 2026. The green box in the photo above shows the active AF-C focus point.

Starting with v0.47.0, movie AF-C and AF-F can also show a green focus box when focus is confirmed. The focus beep applies to photo shooting.

### AF-C beep once

Starting with v0.39.0, **Setup Menu → Beep options → AF-C beep once** is on by default. The camera beeps at the first focus confirmation while you half-press the shutter button or hold AF-ON. Further confirmations update the focus box. Release both buttons, then press either one to hear the tone again on the next focus acquisition.

Set the option to **OFF** to allow the tone to repeat when focus is lost and reacquired during the same hold. The setting is saved on the module card. The screenshot above shows the option enabled.

## 版本更新 / Version history

### v0.39.0

- 新增「AF-C 仅响一次」，默认开启，支持半按快门和 AF-ON。已通过 Z 7 II 实机验证。
- Added **AF-C beep once**, enabled by default for shutter half-press and AF-ON. Verified on a Z 7 II.

### v0.35.0

- 原厂「蜂鸣音选项」新增「对焦提示音」，可按 AF-S、AF-C 或两者筛选合焦提示音。已通过 Z 7 II 实机验证。
- Added **Focus beep** to the camera's **Beep options**, with AF-S only, AF-C only, or both. Verified on a Z 7 II.

### v0.33.0

- 新增照片 AF-C 合焦绿框和原厂蜂鸣提示。
- Added green focus confirmation and the camera's focus-confirmation tone in photo AF-C.
