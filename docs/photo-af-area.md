# 照片 AF 区域模式 / Photo AF-area mode

[English](#english)

## 中文

在照片 **AF-S** 或 **AF-C** 下，按 **i**，选中 **AF 区域模式**，按 **OK**。上排选区域，下排选识别主体。每排每页最多四项，下排图标只显示主体。两排上方的文字显示当前选项名称。

- **黄色底**是光标位置，**浅蓝底**是另一排的选择。浏览其他选项时，**黄色细框**标出进入菜单时的选项，翻回它所在的页面即可看到。
- **上下**切换行，**左右**切换选项，越过页尾会自动翻页。也可用主指令拨盘选区域、副指令拨盘选主体。
- **触摸**图标可选中，点两侧箭头可前后移动。再次点按黄底图标或按 **OK** 应用两排设置。按 **i** 放弃本次更改。
- 启用[自动旋转信息显示](portrait-ui.md)后，横拍和竖拍都可以用方向键和触摸操作。

| 上排选区域 | 下排选主体 |
| --- | --- |
| ![光标在自动区域 AF，下排保留人物](images/photo-af-area/auto-people.png) | ![自动区域 AF 下将光标移到飞机](images/photo-af-area/auto-aircraft.png) |

### 哪些区域能选主体

**宽区域 S、L、C1、C2 和自动区域**支持人物、动物、鸟类、车辆、飞机、[USB 外接识别](usb-external-af.md)或 OFF。可选项随当前模式和可用功能变化。USB 需要连接运行 ZBridge 的设备。

例如，想缩小车辆识别范围，可在上排选 **宽区域 AF（S）**，按下键，在下排选车辆，按 **OK**。取景框和识别范围采用 S 的尺寸，移动步距与 L 相同。选 **OFF** 并确认可恢复原厂 S 的移动步距。直接从照片拍摄菜单或 [f2 快捷键](af-area-shortcut.md)选择 S 也会使用普通 S。

| 宽区域 S · 车辆 | 宽区域 L · 车辆 | 宽区域 L · 外接识别 |
| --- | --- | --- |
| ![在宽区域 S 内识别车辆](images/photo-af-area/wide-s-vehicles.png) | ![切换到宽区域 L 后仍选择车辆](images/photo-af-area/wide-l-vehicles.png) | ![宽区域 L 的主体行选中 USB 外接识别](images/photo-af-area/wide-l-usb.png) |

在同一次选择中，刚选的主体可随 S、L 和自动区域一起切换。[C1 和 C2](custom-wide-area-af.md) 各自保存主体和尺寸。在这里为 C1 或 C2 更换主体并确认，预设尺寸保持不变。宽区域 S 的识别设置单独存放在加载卡[配置目录](quick-start.md#配置目录)的 `WIDES.CFG`，C1/C2 继续使用 `WIDEAF.CFG`。

微点、单点和动态区域的主体行固定为 **OFF**，对象跟踪显示 **--**。此时下排隐藏左右箭头，左右键仍可切换区域。v0.46.0 修复了切回支持主体识别的区域后，箭头旁可能残留白点的问题。

| 单点 AF · OFF | 对象跟踪 · `--` |
| --- | --- |
| ![单点 AF 下主体识别固定为 OFF](images/photo-af-area/single-point-off.png) | ![对象跟踪的主体行显示两条短横线](images/photo-af-area/subject-tracking.png) |

自动区域 AF 下，可将副选择器中央设为「选择中央对焦点」，用摇杆调出白色跟踪框或让白框回中。按减号键退出。 [照片 f2 设置](f2-custom-controls.md#对焦模式切换与白框回中)

### 动态区域 S 和 M 怎么选

照片 **AF-C** 下，如果主体偶尔偏离主对焦点，可用 **动态区域 AF（M）** 扩大辅助范围。主对焦点的位置和大小保持不变，两档均不使用主体识别。

| 模式 | 动态辅助测距候选范围 | 后屏和电子取景器中的八个辅助点 |
| --- | --- | --- |
| S | 原厂 5 × 5 | 距中心 2 格 |
| M | 扩大至 7 × 7 | 距中心 3 格，超出画面的点隐藏 |

这里的格数表示辅助范围，屏幕只画出外围的八个点。HDMI 保留原厂显示。M 的选择不跨关机保存，重新开机后动态区域使用 S。

| 动态区域 S · 距中心 2 格 | 动态区域 M · 距中心 3 格 |
| --- | --- |
| ![动态区域 S 的八个红色辅助点比 M 更靠近主对焦框](images/photo-af-area/dynamic-s-points.png) | ![动态区域 M 的八个红色辅助点围绕主对焦框](images/photo-af-area/dynamic-m.png) |

## English

In photo **AF-S** or **AF-C**, press **i**, highlight **AF-area mode** and press **OK**. Pick the area on the top row and the subject on the bottom row. Each row shows up to four choices per page, with the selected name above it. The lower icons show the subjects alone.

- **Yellow** marks the cursor. **Light blue** marks the choice in the other row. A **thin yellow outline** marks the original choice when it is on the visible page.
- Press **Up/Down** to switch rows and **Left/Right** to move across choices and pages. The main command dial selects the area and the sub-command dial selects the subject.
- Tap an icon to select it or tap a side arrow to move one step. Tap the yellow icon again or press **OK** to apply both choices. Press **i** to cancel.
- With [Auto rotate info](portrait-ui.md) enabled, the direction buttons and touch controls work in landscape and portrait orientation.

| Top row · Area | Bottom row · Subject |
| --- | --- |
| ![Auto-area AF highlighted with People selected below](images/photo-af-area/auto-people.png) | ![Aircraft highlighted under Auto-area AF](images/photo-af-area/auto-aircraft.png) |

### Subject detection

**Wide-area S, L, C1, C2 and Auto-area** support people, animals, birds, vehicles, aircraft, [USB detection](usb-external-af.md) and OFF. Choices depend on the available features and focus mode. USB requires a connected device running ZBridge.

For a smaller vehicle detection area, select **Wide-area AF (S)**, press Down, choose the vehicle icon and press **OK**. Both the frame and detection area use the S dimensions. The frame moves in L increments. Select **OFF** and confirm to restore the standard S increments. Selecting S directly from the Photo Shooting Menu or an [f2 shortcut](af-area-shortcut.md) also selects standard S.

| Wide-area S · Vehicles | Wide-area L · Vehicles | Wide-area L · USB |
| --- | --- | --- |
| ![Vehicles selected for Wide-area S](images/photo-af-area/wide-s-vehicles.png) | ![Vehicles selected for Wide-area L](images/photo-af-area/wide-l-vehicles.png) | ![USB detection selected for Wide-area L](images/photo-af-area/wide-l-usb.png) |

The subject you choose carries across S, L and Auto-area while browsing. [C1 and C2](custom-wide-area-af.md#english) each retain their own subject and dimensions. Confirming a new subject for either preset preserves its dimensions. Wide-area S uses `WIDES.CFG` in the module card’s [settings folder](quick-start.md#settings-folder). C1 and C2 continue to use `WIDEAF.CFG`.

Pinpoint, Single-point and Dynamic-area lock the subject row to **OFF**. Subject tracking shows **--**. The subject row hides its arrows in these modes, and Left and Right still change the area. v0.46.0 fixes white dots that could remain beside the arrows when switching back to an area that supports subject detection.

| Single-point AF · OFF | Subject tracking · Dashes |
| --- | --- |
| ![Single-point AF with subject detection locked to OFF](images/photo-af-area/single-point-areas.png) | ![Two dashes in the subject row for subject tracking](images/photo-af-area/subject-tracking.png) |

In Auto-area AF, assign **Select center focus point** to the sub-selector center to show or recenter the white tracking frame. Press **W (Q)** to exit. [Photo f2 setup](f2-custom-controls.md#af-saf-c-toggle-and-tracking-frame)

### Dynamic-area S and M

In photo **AF-C**, try **Dynamic-area AF (M)** if the subject occasionally moves off the primary focus point. Both sizes keep the same primary point and leave subject detection off.

| Mode | Candidate range for dynamic assistance | Eight assist dots on the rear screen and EVF |
| --- | --- | --- |
| S | Standard 5 × 5 | 2 grid steps from the center |
| M | Expanded 7 × 7 | 3 grid steps from the center. Dots outside the frame are hidden. |

The grid describes the search range. Only the outer dots are drawn. HDMI retains the standard display. The camera returns to S after a power cycle if Dynamic-area AF is still selected.

| Dynamic-area S · 2 steps from center | Dynamic-area M · 3 steps from center |
| --- | --- |
| ![The eight red assist dots in Dynamic-area S sit closer to the primary focus point than in M](images/photo-af-area/dynamic-s-points.png) | ![Eight red assist dots surround the primary focus point in Dynamic-area M](images/photo-af-area/dynamic-m.png) |
