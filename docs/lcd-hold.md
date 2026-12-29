# 操作改进 / Operation improvements

简体中文 | [English](#english)

打开 **设定菜单 → 操作改进**。以下三个显示选项默认关闭，可分别选择 **启用** 或 **禁用**。选中任意一项，按 `?` 查看帮助。按机身的显示屏模式按钮选择对应模式。

| 操作改进 | 显示屏模式 | 启用后的效果 |
| --- | --- | --- |
| 播放时保持 LCD 显示 | 自动显示开关 | 在后屏上播放照片或视频时，遮住眼感应器仍可继续在后屏上观看。拍摄后的自动图像查看保持原厂行为。 |
| 菜单中保持 LCD 显示 | 自动显示开关 | 用 MENU 键在后屏上打开的菜单停留在后屏上。此开关不影响 i 菜单。 |
| 保持取景器开启 | 仅取景器 | 眼睛移开后，取景器仍保持开启。达到相机设定的超时时间后，取景器照常关闭。 |

在「自动显示开关」模式下，播放时按 MENU 键，**菜单中保持 LCD 显示** 控制菜单的显示位置。关闭菜单返回播放后，**播放时保持 LCD 显示** 重新生效。两项设置都不会把取景器中的画面切回后屏。回到实时取景时，眼感应器照常切换显示。

三个显示选项保存在模块加载卡的 `EXTENSIONS/LCDHOLD.CFG` 中。FAT32 卡使用 `Z72EXT/LCDHOLD.CFG`。沿用旧版设置时，两个 LCD 开关保留原值，**保持取景器开启** 默认关闭。

同一子菜单还提供[优雅动画](menu-scroll.md)、[释放模式自动确认](user-settings.md#释放模式)和[连拍分组回放](burst-playback.md#开启或关闭分组)。

以下三项各有单独的位置。按两次 ISO 切换在自定义设定 f13。[自动旋转信息显示](portrait-ui.md)和[控制面板电量显示](control-panel-battery.md)在设定菜单中。 [菜单位置与编号](native-menu-placement.md)

[旧版设定菜单截图（两个 LCD 开关均关闭） / Earlier Setup Menu showing both LCD switches off](images/lcd-hold/playback-and-menus.png)

## 实机菜单 / Camera menu

![Z 7 II R4 实机的「操作改进」菜单和开关状态 / Operation improvements and switch states on a Z 7 II running R4](images/operation-improvements-r4.png)

R4 实机截图，拍摄于 v0.47.0。右侧显示当前开关值，图中「释放模式自动确认」为 OFF。按两次 ISO 切换、自动旋转信息显示和控制面板电量显示现在不在此列表中。

R4 on-camera screenshot from v0.47.0. The values on the right show the current switch states. Auto apply release mode is Off. Double-press ISO shortcut, Auto rotate info, and Control panel battery % are no longer in this list.

## English

Open **Setup Menu → Operation improvements**. The three display switches below default to **Off**. Choose **Enable** or **Disable** for each one, or highlight it and press `?` for help. Use the monitor mode button on the camera to select the corresponding mode.

| Operation improvements | Monitor mode | What happens when enabled |
| --- | --- | --- |
| Keep playback on LCD | Automatic display switch | Covering the eye sensor leaves photos and movies playing on the rear LCD. Automatic image review after a shot is unchanged. |
| Keep menus on LCD | Automatic display switch | Full menus opened on the rear LCD with the MENU button stay there. This switch leaves the i menu unchanged. |
| Keep EVF on | Viewfinder only | The viewfinder stays on when you move your eye away. The camera’s normal timeout still turns it off. |

In **Automatic display switch** mode, if you press MENU during playback, **Keep menus on LCD** determines where the menu appears. **Keep playback on LCD** applies again when you return to playback. Neither LCD switch moves an image from the viewfinder to the monitor. Automatic switching resumes in live view.

The module card stores all three display settings in `EXTENSIONS/LCDHOLD.CFG` or `Z72EXT/LCDHOLD.CFG` on FAT32. When you upgrade from a version with only the two LCD switches, both preferences carry over and **Keep EVF on** starts disabled.

The submenu also includes [Elegant animation](menu-scroll.md#english), [Auto apply release mode](user-settings.md#release-mode), and [Burst playback](burst-playback.md#turn-grouping-on-or-off).

Three switches have a place of their own. The Double-press ISO shortcut is custom setting f13. [Auto rotate info](portrait-ui.md) and [Control panel battery %](control-panel-battery.md#english) are in the Setup Menu. [Menu locations and codes](native-menu-placement.md)
