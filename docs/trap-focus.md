# 陷阱对焦

简体中文 | [English](#english)

在照片拍摄菜单底部的「静音拍摄」之后打开「陷阱对焦」。相机确认所选对焦点合焦时，模块自动释放快门。

| 设置         | 选项                                                                                 |
| ------------ | ------------------------------------------------------------------------------------ |
| 陷阱对焦     | OFF（默认）、ON                                                                      |
| 启动方式     | 按住快门释放按钮、按住 AF-ON 按钮、按住快门释放按钮或者 AF-ON 按钮（默认）、持续检测 |
| 每次拍摄张数 | 1（默认）、2、3、4、5、10、20                                                        |

启动方式右侧的 `AUTO` 表示「持续检测」。在照片拍摄菜单选中「陷阱对焦」并按 `?` 可打开机内帮助。 [菜单帮助与数值显示](menu-help.md)

用 MF 时，把对焦点放在主体上，半按住快门或按住 AF-ON，再转动对焦环。选择「持续检测」时，取景期间无需按住按钮。拍摄一组后，模块等待原厂重新判定失焦并再次合焦。

设置保存在模块加载卡的 `EXTENSIONS/TRAPDEV.CFG`。预拍摄或像素变化拍摄接管快门期间，陷阱对焦暂停。

## English

At the bottom of the Photo Shooting Menu, scroll past **Silent photography** to **Trap focus**. The module releases the shutter when the camera confirms focus at the selected point.

| Setting           | Options                                                                                                |
| ----------------- | ------------------------------------------------------------------------------------------------------ |
| Trap focus        | OFF (default), ON                                                                                      |
| Start mode        | Hold the shutter button halfway, hold AF-ON, hold either button (default), or use continuous detection |
| Shots per trigger | 1 (default), 2, 3, 4, 5, 10, 20                                                                        |

`AUTO` in the Start mode value column means continuous detection. Highlight **Trap focus** in the Photo Shooting Menu and press `?` for on-camera help. [Menu help and values](menu-help.md#english)

In MF, place the focus point on the subject. Hold the shutter button halfway or hold AF-ON and turn the focus ring. Continuous detection runs in live view without a held button. After a group of shots, trap focus waits for the camera to register loss of focus and then confirm focus again.

These settings are saved in `EXTENSIONS/TRAPDEV.CFG` on the module card. Trap focus pauses while pre-capture or pixel shift controls the shutter.

## 版本更新 / Version history

### v0.26.0

- 首次纳入正式 SD 组合模块。陷阱对焦使用原厂合焦结果触发拍摄，提供四种启动方式和每次 1、2、3、4、5、10 或 20 张的选项。
- 开关、启动方式和张数统一保存在 `Z72APP.CFG`。初始为 OFF，启动方式默认半按快门或 AF-ON，每次默认拍 1 张。
- First release in the combined SD module. Trap focus uses the camera’s focus confirmation and offers four start modes and 1, 2, 3, 4, 5, 10, or 20 shots per trigger.
- The switch, start mode, and shot count are saved in `Z72APP.CFG`. The defaults are Off, shutter half-press or AF-ON, and one shot.
