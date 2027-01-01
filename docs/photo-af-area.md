# AF 区域模式 / AF-area mode

[English](#english)

<a id="af-status"></a>
## 取景时查看 AF 区域和识别主体

从 v0.48.0 起，照片和视频取景时，看后屏或电子取景器顶栏中对焦模式右侧的图标。**左边是 AF 区域，右边是当前选定的识别主体**。即使画面里暂时没有目标，也能确认相机正在寻找哪类主体。识别到目标后，画面中的对焦框会标出它的位置。

下图从上到下依次为宽区域 **S、L**、自定义宽区域 **C1、C2** 和自动区域 **A**。每行从左到右依次为 **OFF**（关闭主体识别）、人物、动物、鸟类、飞机、车辆和 USB 外接识别。

![五种 AF 区域与七种主体识别设置的图标对照](images/photo-af-area/hud-area-subject.png)

下面两张 Z 7II 实机截图都使用 **AF-C** 和 **C2**。从人物切到动物后，C2 右侧的人像变成了动物图标。用照片 f2 临时切换主体时，顶栏也会跟着更新。重新选入 C1 或 C2 后，图标随预设恢复。

| C2 · 人物 | C2 · 动物 |
| --- | --- |
| ![AF-C 右侧显示 C2 和人像图标](images/photo-af-area/hud-c2-people.png) | ![AF-C 右侧显示 C2 和动物图标](images/photo-af-area/hud-c2-animals.png) |

## 视频 AF 区域模式

从 v0.47.0 起，在视频 **AF-S、AF-C 或 AF-F** 下，打开 **i → AF 区域模式**。上排选区域，下排选主体，按 OK 确认。视频拍摄菜单和对焦拨盘也可选择扩展区域。视频 AF-C 和 AF-F 提供主体跟踪。

宽区域 S、L、C1、C2 和自动区域可选人物、动物、鸟类、飞机、车辆、外接识别和关闭。视频 C1／C2 的尺寸和主体在视频拍摄菜单的「自定义宽区域 AF」中分别保存。 [C1／C2 设置](custom-wide-area-af.md) · [视频 g2 按键](g2-custom-controls.md)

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

在相应拍摄菜单开启「自动主体识别」后，这些区域还可选「自动识别」。 [自动主体识别](auto-subject-detection.md)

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

### 动态区域 S、M 和 L 怎么选

照片 **AF-C** 下，主体容易偏离主对焦点时，可以用 M 或 L 扩大辅助范围。从 v0.47.0 起，i 菜单和取景对焦拨盘都按 **S → M → L** 排列。三档共用相同的主对焦点位置和大小，主体识别均为 OFF。

| 模式 | 动态辅助测距候选范围 | 后屏和电子取景器中的八个辅助点 |
| --- | --- | --- |
| S | 原厂 5 × 5 | 距中心 2 格 |
| M | 7 × 7 | 距中心 3 格，超出画面的点隐藏 |
| L | 9 × 9 | 距中心 4 格，超出画面的点隐藏 |

这里的格数表示辅助范围，屏幕只画出外围的八个点。HDMI 保留原厂显示。M 和 L 的选择仅在本次开机内有效，重新开机时动态区域使用 S。

| 动态区域 S · 距中心 2 格 | 动态区域 M · 距中心 3 格 |
| --- | --- |
| ![动态区域 S 的八个红色辅助点比 M 更靠近主对焦框](images/photo-af-area/dynamic-s-points.png) | ![动态区域 M 的八个红色辅助点围绕主对焦框](images/photo-af-area/dynamic-m.png) |

| i 菜单选中动态区域 L | 取景中的动态区域 L |
| --- | --- |
| ![i 菜单依次显示 S、M、L，光标位于 L](images/photo-af-area/dynamic-l-picker.png) | ![AF-C 取景顶栏显示 L，八个红色辅助点围绕主对焦框](images/photo-af-area/dynamic-l-live.png) |

## Movie AF-area mode

Starting with v0.47.0, in movie **AF-S, AF-C or AF-F**, open **i → AF-area mode**. Pick the area in the top row and the subject in the bottom row, then press OK. The Movie Shooting Menu and command dial also offer extended areas. Movie AF-C and AF-F offer Subject tracking.

Wide-area S, L, C1, C2 and Auto-area can detect people, animals, birds, aircraft, vehicles, or an external subject. Choose Off to disable detection. Set movie C1/C2 size and subject in **Movie Shooting Menu → Custom wide-area AF**. [C1/C2 setup](custom-wide-area-af.md#english) · [Movie g2 controls](g2-custom-controls.md#english)

## English

In photo **AF-S** or **AF-C**, press **i**, highlight **AF-area mode** and press **OK**. Pick the area on the top row and the subject on the bottom row. Each row shows up to four choices per page, with the selected name above it. The lower icons show the subjects alone.

- **Yellow** marks the cursor. **Light blue** marks the choice in the other row. A **thin yellow outline** marks the original choice when it is on the visible page.
- Press **Up/Down** to switch rows and **Left/Right** to move across choices and pages. The main command dial selects the area and the sub-command dial selects the subject.
- Tap an icon to select it or tap a side arrow to move one step. Tap the yellow icon again or press **OK** to apply both choices. Press **i** to cancel.
- With [Auto rotate info](portrait-ui.md) enabled, the direction buttons and touch controls work in landscape and portrait orientation.

| Top row · Area | Bottom row · Subject |
| --- | --- |
| ![Auto-area AF highlighted with People selected below](images/photo-af-area/auto-people.png) | ![Aircraft highlighted under Auto-area AF](images/photo-af-area/auto-aircraft.png) |

<a id="af-status-english"></a>
### AF area and subject in live view

Starting with v0.48.0, look next to the focus mode at the top of the monitor or viewfinder in photo or movie mode. **The left symbol shows the AF area. The right symbol shows the selected subject type**, even when the camera has yet to find a subject. A focus box in the scene marks a detected subject.

In the [icon chart and Z 7II screenshots](#af-status), the rows show Wide-area **S**, **L**, **C1**, **C2** and Auto-area **A**. Each row reads from left to right as **OFF** (detection disabled), People, Animals, Birds, Aircraft, Vehicles and USB external recognition.

Both screenshots show **AF-C** and **C2**. The symbol beside C2 changes from People to Animals. The display also follows temporary changes made with the photo f2 subject cycle. Reselecting C1 or C2 restores the saved subject and its icon.

### Subject detection

**Wide-area S, L, C1, C2 and Auto-area** support people, animals, birds, vehicles, aircraft, [USB detection](usb-external-af.md) and OFF. Choices depend on the available features and focus mode. USB requires a connected device running ZBridge.

Turn on **Auto subject detection** in the corresponding shooting menu to add **Auto detection** to these areas. [Auto subject detection](auto-subject-detection.md#english)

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

### Dynamic-area S, M and L

In photo **AF-C**, choose M or L for more assistance when a subject moves away from the primary focus point. Starting with v0.47.0, the i menu and the live-view AF-area dial both list **S → M → L**. All three sizes use the same primary point with subject detection off.

| Mode | Candidate range for dynamic assistance | Eight assist dots on the rear screen and EVF |
| --- | --- | --- |
| S | Standard 5 × 5 | 2 grid steps from the center |
| M | 7 × 7 | 3 grid steps from the center. Dots outside the frame are hidden. |
| L | 9 × 9 | 4 grid steps from the center. Dots outside the frame are hidden. |

The grid describes the search range. Only the outer dots are drawn. HDMI retains the standard display. The camera returns to S after a power cycle if Dynamic-area AF is still selected.

| Dynamic-area S · 2 steps from center | Dynamic-area M · 3 steps from center |
| --- | --- |
| ![The eight red assist dots in Dynamic-area S sit closer to the primary focus point than in M](images/photo-af-area/dynamic-s-points.png) | ![Eight red assist dots surround the primary focus point in Dynamic-area M](images/photo-af-area/dynamic-m.png) |

| Dynamic-area L in the i menu | Dynamic-area L in live view |
| --- | --- |
| ![The i menu lists S, M and L in order, with L highlighted](images/photo-af-area/dynamic-l-picker.png) | ![The AF-C status bar shows L and eight red assist dots surround the primary point](images/photo-af-area/dynamic-l-live.png) |
