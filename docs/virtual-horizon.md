# 水平仪样式 / Virtual horizon style

在 **自定义设定菜单 → d14 水平仪样式** 中选择 Type A、Type B 或 Type C。回到取景后，按 **DISP** 切到显示水平仪的页面。使用[自定义照片 DISP 页面](custom-disp.md)时，在所用预设中启用「水平仪」。

| 样式 | 显示 |
| --- | --- |
| **Type A** | 外侧长线随横滚倾斜，镜头向下压时中央短线上移，向上抬时短线下移。两轴各自归零时，对应线段变绿。 |
| **Type B** | 底部标尺显示横滚，右侧标尺显示俯仰。两轴各自归零时，对应标尺变绿。 |
| **Type C** | Z 7II 原厂水平仪，首次使用默认选中。 |

菜单右侧显示实际生效的 **A**、**B** 或 **C**。进入子菜单时聚焦当前样式，确认并保存成功后更新。选择保存在实际加载 `Z72APP.BIN` 的卡上的 `EXTENSIONS/HORIZON.CFG`。

## 实机照片 / On-camera photos

2026-12-09，用户确认三种样式通过 Z 7II 实机验收。下图展示了三种水平仪与取景网格、直方图和焦距显示同屏时的效果。

### Type A

![Type A 实机取景，中央有横滚长线和俯仰短线](images/virtual-horizon-type-a.jpg)

### Type B

![Type B 实机取景，横滚标尺在底部，俯仰标尺在右侧](images/virtual-horizon-type-b.jpg)

### Type C

![Type C 实机取景，显示 Z 7II 原厂水平仪](images/virtual-horizon-type-c.jpg)

## English

Choose **Type A**, **Type B**, or **Type C** in **Custom Settings Menu → d14 Virtual horizon style**, then press **DISP** in live view to reach a page with the virtual horizon enabled. If you use [Custom photo DISP pages](custom-disp.md), enable the virtual horizon for the desired preset.

- **Type A** uses long outer lines to indicate roll and short center marks to indicate pitch. The short marks move up when you tilt the lens down and down when you tilt it up. Each indicator turns green when its axis is level.
- **Type B** shows roll at the bottom and pitch at the right edge. Each scale turns green when its axis is level.
- **Type C** uses the Z 7II virtual horizon and is selected by default.

The menu row shows the active letter. The picker opens with the current style highlighted and updates it after a successful save. The setting is stored in `EXTENSIONS/HORIZON.CFG` on the card that loaded `Z72APP.BIN`. The user verified all three styles on a Z 7II on December 9, 2026, as shown in the photographs above.

## 版本更新 / Version history

### v0.40.0

- 修复水平仪与构图参考图同屏时，自动切回 LCD 后出现的中央方框。已通过 Z 7 II 实机验证。 [构图辅助](composition-reference.md#v0400)
- Fixed a central rectangle that could appear when returning to the rear monitor with both the virtual horizon and a composition reference visible. Verified on a Z 7 II. [Composition reference](composition-reference.md#v0400)

### v0.33.0

- 修正 Type A 的俯仰指示方向，与 Z50II 一致。
- Corrected the Type A pitch indicator direction to match the Z50II.

### v0.32.0

- 设定菜单新增「水平仪样式」，可选中央双轴 Type A、边缘标尺 Type B 或原厂 Type C，菜单右侧显示当前样式。三种样式均已通过 Z 7II 实机验收。
- Added **Virtual horizon style** to the Setup Menu with a central two-axis display in Type A, edge scales in Type B, and the stock display in Type C. The active style appears on the right. All three styles were verified on a Z 7II.
