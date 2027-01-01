# AF-area shortcuts / AF 区域快捷切换

<a id="movie-g2"></a>
## 视频 g2 / Movie g2 · v0.46.0

在[视频 g2 自定义控制](g2-custom-controls.md)中为按键指定固定区域，或选择「循环切换 AF 区域模式」。每个按键单独勾选，选择「完成」保存。单按前进一项，松开后保留选择。录像键仍用于启停录像。

视频有 10 个可选项，包括单点、宽区域 S、宽区域 L 和自动区域各自的普通／人物／动物选项，以及 C1、C2。在「视频拍摄菜单 → 自定义宽区域 AF」中分别设置视频 C1／C2 的大小和识别主体。照片 f2 使用自己的预设和循环列表。

In [movie g2](g2-custom-controls.md#english), assign a fixed area or **Cycle AF-area mode** and choose **Done** to save each button’s list. The ten choices are Single-point, Wide-area S, three variants each of Wide-area L and Auto-area (standard, people, animals), C1 and C2. Edit movie C1/C2 separately in **Movie Shooting Menu → Custom wide-area AF**.

## 照片 f2 / Photo f2

In the **Custom Setting Menu → f2 Custom controls**, select Fn1, Fn2, AF-ON, the sub-selector center, movie-record in photo mode, playback, release mode, delete, any multi-selector direction or OK. The **Press** section has two area shortcuts.

- **AF-area mode** assigns one fixed area. Press the button once to select it.
- **Cycle AF-area mode** advances to the next checked area on each press. Holding the button does not repeat the action. The area stays selected after release.

### Cycle AF-area mode

1. Highlight **Cycle AF-area mode** and press Right or OK. Each button has its own list. All areas start checked on an unassigned button, including separate Wide-area L and Auto-area subject variants.
2. Use Up and Down to highlight an area. Press Right or OK to toggle its checkmark. Keep at least one area checked.
3. Select **Done** at the top and press OK to replace the previous assignment. Press Left to leave without changing it.

For example, check only **Single-point AF**, **Wide-area AF (L)** and **Auto-area AF** on Fn1. Starting at Single-point, three presses select Wide L, Auto-area and Single-point in turn. Fn2 can have a different list.

The cycle follows the order shown in the area list, starting after the current area even when it is unchecked. It skips areas unavailable in the current focus mode. Pinpoint requires AF-S. Dynamic-area and Subject tracking require AF-C. If no other checked area is available, nothing changes.

### 循环切换 AF 区域模式

在 **自定义设定菜单 → f2 自定义控制** 中选择 Fn1、Fn2、AF-ON、辅助选择器中央、录像键、播放键、释放模式键、删除键、四个方向按钮或 OK。在「按下」中选择「AF 区域模式」可直接切换到固定区域，选择「循环切换 AF 区域模式」则每按一次切换到下一个勾选的区域。按住不会连续切换，松开后保持新区域。

1. 选中「循环切换 AF 区域模式」并按右键或 OK。每颗按键单独设置，初次分配时默认全选。
2. 按上下键移动光标，按右键或 OK 勾选或取消勾选。至少保留一个区域。
3. 选择顶部的「完成」并按 OK 保存。按左键退出可保留原分配。

按下按钮后，从当前区域开始按列表顺序循环，自动跳过当前对焦模式不可用的区域。微点 AF 仅用于 AF-S，动态区域 AF 和主体跟踪仅用于 AF-C。若没有其他可用选项则保持原区域。

<a id="subject-cycle"></a>
### 循环切换主体识别 / Cycle subject detection · v0.47.0

在照片 **f2 自定义控制**中选一颗按键，在「按下」中打开「循环切换主体识别」。勾选人物、动物、鸟类、车辆、飞机或外接识别中需要的项目，至少保留一项。按左键或点右上角返回箭头保存。每颗按键的列表独立保存在模块加载卡的 `EXTENSIONS/AFSUBJ.CFG`，FAT32 卡使用 `Z72EXT`。

在照片 **AF-S** 或 **AF-C** 的宽区域 S、L、C1、C2 或自动区域取景时，每按一下切到下一个勾选的主体，保留当前 AF 区域和焦点位置。[取景顶栏](photo-af-area.md#af-status)的区域标识保持不变，右侧图标显示切换后的主体。重新选入 C1/C2 时恢复该预设保存的主体。选中单点等区域时，按键保持当前设置。

<a id="subject-cycle-english"></a>
In photo **f2 Custom controls**, choose a button and open **Press → Cycle subject detection**. Check one or more subjects from People, Animals, Birds, Vehicles, Aircraft and External recognition. Press Left or tap the top-right back arrow to save. Each button has its own list in `EXTENSIONS/AFSUBJ.CFG` on the module card (`Z72EXT` on FAT32).

In photo **AF-S** or **AF-C** with Wide-area S, L, C1, C2 or Auto-area, each press selects the next checked subject while keeping the AF area and focus point in place. The [live-view icon](photo-af-area.md#af-status-english) shows the new subject beside the same area. Reselecting C1 or C2 restores the preset's saved subject. In areas such as Single-point AF, the button leaves the current selection in place.

实机确认通过。 / Verified on a Z 7 II.

| Fn2 按键分配 / Fn2 assignment | 主体勾选 / Subject checklist |
| --- | --- |
| ![Fn2 已分配循环切换主体识别](images/af-area-shortcut/subject-cycle-fn2.jpg) | ![主体列表勾选人物和动物](images/af-area-shortcut/subject-cycle-checklist.jpg) |

### Available areas / 可选区域

The fixed **Wide-area AF (S)** shortcut selects standard S. To enable detection in S, choose a subject in the photo i menu or use the f2 subject cycle. [Photo i menu](photo-af-area.md#english) · [Cycle subject detection](#subject-cycle-english)

固定快捷键中的 **宽区域 AF（S）** 选择普通 S。可通过照片 i 菜单或 f2 主体循环为 S 启用识别。 [照片 i 菜单](photo-af-area.md) · [循环切换主体识别](#subject-cycle)

| AF area / 区域 | Choices / 选项 |
| --- | --- |
| Pinpoint / 微点 | Pinpoint AF / 微点 AF |
| Single-point / 单点 | Single-point AF / 单点 AF |
| Dynamic-area / 动态区域 | [S, M, L (AF-C) / S、M、L（仅 AF-C）](photo-af-area.md) |
| Wide-area / 宽区域 | S and L, including separate subject variants for L / S、L，L 可按主体分别选择 |
| Custom wide-area / 自定义宽区域 | [C1, C2 / C1、C2](custom-wide-area-af.md) |
| Subject tracking / 主体跟踪 | [Subject tracking in photo AF-C / 照片 AF-C 主体跟踪](subject-tracking.md) |
| Auto-area / 自动区域 | Auto-area AF, including separate subject variants / 自动区域 AF，可按主体分别选择 |

- Shortcuts are **unassigned by default**. Each button can select a different target.
- The assignment row shows `--` until configured. A fixed area shows its icon, while a cycle shows a checkmark. The Custom controls overview shows the corresponding icon and name.
- The scrolling assignment list preserves the original functions, submenus, and help actions. Choose **None**, or **Default function** for an added button, to clear the shortcut. Assigning another function also replaces it. Leaving the area submenu without confirming preserves the previous choice.
- A shortcut selects an area; it does not start autofocus. Reassigning AF-ON therefore replaces its normal AF-ON action. To switch and focus only while a button is held, use [Hold: AF area + AF-ON](#hold-for-another-area-and-af-on--按住切换区域并对焦).
- The shortcut applies to photo live view on LCD and EVF. Photo shortcuts are inactive in menus, playback, the information display and magnified view. Movie mode uses its own g2 assignments. Native AF availability rules still apply, including the focus-mode restrictions for pinpoint and dynamic-area AF.

- 各按键默认均**未分配**，可分别指定不同区域。
- 未分配时列表右侧显示 `--`。固定区域显示所选区域的图标，循环切换显示勾选标记。自定义控制总览显示对应图标和名称。
- 列表保留原厂功能、子菜单和帮助入口，右侧滚动条提示列表位置。选择「无」或新增按键的「原厂功能」可取消快捷功能。重新分配其他原厂功能后，新分配生效。进入区域子页后直接返回不会更改设置。
- 此功能只切换区域，不启动自动对焦；把 AF-ON 改为此功能后，该键不再执行原来的 AF-ON 动作。如需仅在按住时切换并对焦，请使用[按住 AF 区域 + AF-ON](#hold-for-another-area-and-af-on--按住切换区域并对焦)。
- 适用于照片 LCD 和取景器取景。菜单、回放、参数信息页及放大取景不触发照片区域快捷键。视频使用独立的 g2 分配。继续遵守原厂 AF 区域可用性规则，包括微点及动态区域与对焦模式之间的限制。

On the module card, `EXTENSIONS/AFAREA.CFG` stores the original five button assignments, `EXTENSIONS/AFKEYS.CFG` stores the playback, release mode, and delete assignments, and `EXTENSIONS/AFNAV.CFG` stores the multi-selector and OK assignments added in v0.38.0. The stored area ID also selects its subject variant. C1 and C2 use their own saved subjects.

原有五颗键的分配保存在加载卡的 `EXTENSIONS/AFAREA.CFG`，播放键、释放模式键和删除键的分配保存在 `EXTENSIONS/AFKEYS.CFG`。v0.38.0 新增的方向按钮和 OK 的分配保存在 `EXTENSIONS/AFNAV.CFG`。带主体的区域快捷键会选择对应的区域及主体。C1 和 C2 使用各自保存的主体。

The cycle lists use `AFCYCLE.CFG` in the [settings folder](quick-start.md#settings-folder). Each button has a separate mask keyed by the existing area IDs. Zero means unassigned. The fixed-area files keep their previous format. Existing cycle selections carry over. Check any additional subject variants you want to cycle through. Reassigning a button through f2 replaces its previous function, including any previous cycle for that button.

循环列表保存在[配置目录](quick-start.md#配置目录)中的 `AFCYCLE.CFG`。每颗按键单独保存，零表示未分配。固定区域配置文件沿用原格式。已保存的循环列表会沿用原勾选项，如需循环切换更多主体，可在 f2 补选。重新分配按键将替换该键原来的功能。

## Hold for another area and AF-ON / 按住切换区域并对焦

> Not tested on a camera yet. So far the compiled code has only run in an ARM emulator on a computer. 尚未经过实机验证。目前只在电脑上用 ARM 仿真运行过编译后的代码。

**Hold: AF area + AF-ON** is another entry under **Press** in photo **f2**. Movie **g2** does not have it. While the button is held, the camera uses the area chosen for that button and focuses as if AF-ON were pressed. On release it stops focusing and returns to the area you were using. For example, stay in Single-point AF and hold Fn1 for Auto-area AF (People).

- Choose one of the camera's own ten areas for each button. Dynamic-area (M) and (L), C1, C2, Subject tracking, and the bird, aircraft, vehicle, and external areas are not offered for holding yet. You can hold from any of them except Subject tracking, and they come back on release.
- Every Custom controls button except AF-ON can have this function. The **AF-ON button must keep its AF-ON function** in f2, because the hold uses the same function. If AF-ON is assigned to something else, the hold does nothing.
- It works in AF-S and AF-C, not in MF. Pinpoint needs AF-S and Dynamic-area needs AF-C. With the wrong focus mode the hold does nothing. It also does nothing while Auto capture or Pre-capture is on.
- You can take pictures while holding. The area does not change during an exposure, so a hold that starts during a burst takes effect after it, and a release during a burst stops focusing at once and restores the area after it.
- If you hold two such buttons, the one pressed last counts.
- The area and subject icon in live view shows the held area. With the [Digital teleconverter](digital-teleconverter.md) on, held wide areas keep the size that fits the crop.
- Opening the MENU or switching to movie mode ends the hold. Press again to continue. The i menu, the information display, and playback only pause focusing, and the i menu shows the temporary area until you release the button and close it. Image review after a shot does not stop focusing. A new press during image review takes effect when live view is back, if you still hold the button.
- In magnified view a new press does nothing. If you zoom in during a hold and release the button there, focusing stops and your own area returns when the normal view is back.
- If you choose another area or subject yourself during a hold, for example with **Cycle subject detection** on another button, that choice stays after release.
- If the focus mode changes during a hold and your own Pinpoint or Dynamic area is no longer allowed, Single-point is selected.
- **Turning the camera off during a hold may leave the temporary area selected.** Release the button first and wait until the area has changed back.
- If your own area is an extension area and you press MENU during a hold, the AF-area menu shows the camera area behind it. Leave that menu without choosing an area to keep yours.
- While you hold an added button that has one of the camera's own functions, a hold on Fn1 may start only after you release that button.
- Trap focus started with AF-ON also starts with this function.
- In [Feature modules](feature-modules.md#english) the hold belongs to **f2 controls**. It needs no other switch.
- With [C30, C60 or C120](c-series.md#english) selected, the camera waits for the shutter in movie view. A new hold does nothing there, like the other f2 functions. During a hold the camera does not get ready for such a burst, so release the button first. If a burst starts anyway, it uses the held area and keeps focusing, and your own area returns after it.
- If you switch to movie mode or turn the mode dial to or from U1, U2, or U3 during a hold, your own area returns when you go back to the mode you came from. **Go back before you turn the camera off**, or the temporary area may stay selected there.

**按住 AF 区域 + AF-ON** 是照片 **f2** 的「按下」中的另一个项目。视频 **g2** 没有此项。按住按键期间，相机使用为该键选择的区域，并像按下 AF-ON 一样对焦。松开后停止对焦，回到原来的区域。例如平时使用单点 AF，按住 Fn1 时使用自动区域 AF（人物）。

- 每个按键可选择相机自带的十个区域之一。动态区域 M 和 L、C1、C2、主体跟踪以及鸟类、飞机、车辆和外接识别区域暂时不能作为按住时的区域。除主体跟踪外，可以从这些区域开始按住，松开后会恢复。
- 除 AF-ON 外，自定义控制中的按键都可以使用此功能。**AF-ON 键必须在 f2 中保留 AF-ON 功能**，因为按住时使用同一功能。如果 AF-ON 已改为其他功能，按住不起作用。
- 适用于 AF-S 和 AF-C，不适用于 MF。微点需要 AF-S，动态区域需要 AF-C。对焦模式不符时按住不起作用。自动拍摄或预拍摄开启时，按住也不起作用。
- 按住时可以拍摄。曝光过程中不会切换区域：连拍中开始按住，会在连拍结束后生效；连拍中松开，会立即停止对焦，并在连拍结束后恢复区域。
- 同时按住两个这样的按键时，以最后按下的为准。
- 取景画面中的区域与主体图标显示按住时的区域。[数码增距](digital-teleconverter.md)开启时，按住使用的宽区域仍按裁切比例显示。
- 按 MENU 打开菜单或切换到视频模式会结束按住，需要重新按下。i 菜单、信息显示和回放只会暂停对焦；松开按键并关闭 i 菜单之前，i 菜单显示临时区域。拍摄后的照片查看不会停止对焦。在照片查看期间新按下并保持按住，会在回到取景后生效。
- 放大显示时按下不起作用。如果按住期间放大显示并在那里松开，会停止对焦，回到正常显示后恢复原来的区域。
- 按住期间自行选择的其他区域或主体（例如用另一颗键「循环切换主体识别」），松开后会保留。
- 如果按住期间对焦模式改变，原来的微点或动态区域不再可用，则改为单点。
- **按住时关闭相机，可能会保留临时区域。** 请先松开按键，等区域恢复后再关机。
- 如果原来使用扩展区域，并在按住时按 MENU，AF 区域菜单会显示它所基于的相机区域。不选择任何区域直接退出，即可保留原来的区域。
- 按住设有相机原厂功能的新增按键时，Fn1 的按住功能可能要等松开该键后才开始。
- 设为由 AF-ON 启动的陷阱对焦，也会由此功能启动。
- 在[功能开关](feature-modules.md)中，按住功能属于「f2 自定义控制」，不需要其他开关。
- 选择 [C30、C60 或 C120](c-series.md) 后，相机在视频取景中等待快门，此时新按下不起作用，与其他 f2 功能相同。按住期间相机不会为这种连拍做准备，请先松开按键。如果连拍仍然开始，会使用按住时的区域并继续对焦，结束后恢复原来的区域。
- 按住时切换到视频模式，或把模式拨盘转到 U1、U2、U3 或从这些档位转出，原来的区域会在回到原模式时恢复。**请先回到原模式再关机**，否则那里可能会保留临时区域。

Assignments are stored in `EXTENSIONS/AFHOLD.CFG`. 分配保存在 `EXTENSIONS/AFHOLD.CFG`。

## Cycle AF-area mode verification / 循环切换 AF 区域模式验证

循环切换功能已在 Z 7 II 实机验证。 Cycle AF-area mode was verified on a Nikon Z 7 II.


On December 23, 2026, the tester confirmed that **Cycle AF-area mode** worked on a Nikon Z 7 II with fork build `v0.42.0+lab.6` and host `1.70-r5`.

In QEMU, the f2 menu loaded a saved list, updated checkmarks on both pages and retained the edited list after **Done**. A separate ARM test with simulated camera services checked all 512 possible selection masks in AF-S and AF-C, including the empty mask that the menu prevents users from saving.

2026 年 12 月 23 日，测试者确认 **循环切换 AF 区域模式** 在 Nikon Z 7 II 实机上工作正常，使用本分支的 `v0.42.0+lab.6` 模块和 `1.70-r5` 主机固件。

QEMU 验证了 f2 菜单读取已保存的列表、两页勾选标记的更新，以及选择「完成」后重新打开列表时保留更改。独立的 ARM 测试使用模拟的相机服务，在 AF-S 和 AF-C 下分别检查了全部 512 种组合，包括菜单不允许保存的空列表。

| Fn2 分配 / Fn2 assignment | AF 区域勾选 / AF-area checklist |
| --- | --- |
| ![Fn2 已分配「循环切换 AF 区域模式」 / Fn2 assigned to Cycle AF-area mode](images/af-area-shortcut/cycle-assignment-fn2.png) | ![循环列表分别显示宽区域 L、宽区域 L－人物和宽区域 L－动物 / The cycle list shows separate Wide-area L, L-people and L-animals entries](images/af-area-shortcut/cycle-area-checklist.png) |

## Earlier fixed-area shortcut verification / 原有固定区域快捷键验证

**Hardware verified.** On November 13, 2026, the user confirmed the 50,140-byte complete combined module passed camera testing. The six photographs below show English and Simplified Chinese overviews, button assignment lists, and AF-area choices. Fn1 is assigned Single-point AF and Fn2 shows Wide-area AF (L); the overview retains its title and camera diagram while displaying the assigned name and icon.

**已实机验证。** 2026-11-13，用户确认 50,140 字节完整组合模块通过实机验证。以下六张照片展示英文和简体中文的自定义控制总览、按键分配列表及区域选择子页。Fn1 分配为单点 AF，Fn2 显示宽区域 AF（L）；总览中的名称、图标、标题和相机示意图均正常显示。

![Hardware-verified English Custom controls overview / 已实机验证的英文自定义控制总览](images/z7ii-af-area-shortcut-overview-en.jpg)

![Hardware-verified English button assignment and area icon / 已实机验证的英文按键分配及区域图标](images/z7ii-af-area-shortcut-assignment-en.jpg)

![Hardware-verified English AF-area choices / 已实机验证的英文 AF 区域选择](images/z7ii-af-area-shortcut-areas-en.jpg)

![Hardware-verified Chinese Custom controls overview / 已实机验证的中文自定义控制总览](images/z7ii-af-area-shortcut-overview-zh-cn.jpg)

![Hardware-verified Chinese button assignment and area icon / 已实机验证的中文按键分配及区域图标](images/z7ii-af-area-shortcut-assignment-zh-cn.jpg)

![Hardware-verified Chinese AF-area choices / 已实机验证的中文 AF 区域选择](images/z7ii-af-area-shortcut-areas-zh-cn.jpg)

Local checks cover five buttons and ten targets, press/hold/release behavior, native availability, LCD/EVF context isolation, original assignments and submenus, configuration migration, scrolling, and ten button-switch round trips. The assigned name is substituted only when its native text widget is drawn; the module delegates to the original text renderer without starting another whole-window render. The public-source build for that verification matched the hardware-tested module byte for byte.

本地检查覆盖五个按键与十个目标、按下／按住／松开行为、原厂区域限制、LCD／取景器上下文、原厂功能与子菜单、配置迁移、滚动及十次按钮往返。区域名称只在原厂文字控件正常绘制时替换，并继续调用原厂文字绘制函数，不额外启动整窗重绘。当时的发布源码构建结果与实机测试模块逐字节一致。

## 版本更新 / Version history

### v0.33.0

- 播放键、释放模式键和删除键也可分配 AF 区域快捷切换。 [照片 f2 按钮自定义](f2-custom-controls.md)
- AF-area shortcuts can now be assigned to the playback, release mode, and delete buttons. [Photo f2 Custom controls](f2-custom-controls.md#english)

### v0.1.0-preview.51

- 修复 f2 的 AF 区域快捷切换在部分右键输入下无法打开区域选择子菜单的问题。已在 Z 7 II 上确认可正常打开区域选择二级菜单。
- Restored access to the AF-area shortcut target submenu from the alternate Right input in f2. The area selection submenu opened normally in Z 7 II testing.

### v0.1.0-preview.33

- f2 的同一个按键可以在 AF 区域快捷切换和构图辅助之间重新分配。自定义控制总览显示当前分配的功能。
- An f2 button can be reassigned between an AF-area shortcut and Composition reference. The Custom controls overview shows the active assignment.

### v0.1.0-preview.22

- AF 区域快捷切换新增照片 AF-C 的「主体跟踪」。
- Added Subject tracking in photo AF-C as an AF-area shortcut target.

### v0.1.0-preview.21

- AF 区域快捷切换新增宽区域 AF（C1/C2）。
- Added Wide-area AF (C1/C2) as shortcut targets.

### v0.1.0-preview.11

- 首次在 f2「自定义控制」中加入 AF 区域快捷切换。五个按键可分别指定区域，按一下切换。
- Added AF-area shortcuts to f2 Custom controls. Each of the five buttons can select its assigned area with one press.
- 按键分配随 SD 设置保存，原有功能与帮助入口继续可用。已分配的区域在列表和总览中显示名称或图标。
- Assignments are saved with the SD module settings, and native functions and help remain accessible. The assignment list and overview show the selected area name or icon.
