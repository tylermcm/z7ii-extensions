# AF-area shortcuts / AF 区域快捷切换

Assign a photo AF-area shortcut through the camera's native **f2 → Custom controls** menu. Fn1, Fn2, AF-ON, the sub-selector center, the movie-record button, the playback, release mode, and delete buttons, the four multi-selector directions, and OK each have an **AF-area mode** entry immediately below **Press**. Pressing an assigned button selects its configured area and keeps it selected after release. Holding the button does not repeat the action.

在原厂照片 **f2 → 自定义控制** 中，为 Fn1、Fn2、AF-ON、辅助选择器中央、录像键、播放键、释放模式键、删除键、四个方向按钮和 OK 提供 **AF 区域模式**。该项目位于「按下」标题的下一项。按一次切换到指定区域并保持，按住不重复触发，松开不恢复原区域。

| AF area / 区域 | Choices / 选项 |
| --- | --- |
| Pinpoint / 微点 | Pinpoint AF / 微点 AF |
| Single-point / 单点 | Single-point AF / 单点 AF |
| Dynamic-area / 动态区域 | Dynamic-area AF / 动态区域 AF |
| Wide-area / 宽区域 | S, L, L-people, L-animals / S、L、L-人物、L-动物 |
| Custom wide-area / 自定义宽区域 | [C1, C2 / C1、C2](custom-wide-area-af.md) |
| Subject tracking / 主体跟踪 | [Subject tracking in photo AF-C / 照片 AF-C 主体跟踪](subject-tracking.md) |
| Auto-area / 自动区域 | Normal, people, animals / 普通、人物、动物 |
| USB external recognition / USB 外接识别 | [Wide-area AF and Auto-area AF (external) / 宽区域 AF 和自动区域 AF（外接）](usb-external-af.md) |

- Shortcuts are **unassigned by default**. Each button can select a different target.
- The assignment row shows `--` until configured, then shows the selected area's icon. The native Custom controls overview shows the matching icon and localized area name.
- The scrolling assignment list preserves the original functions, submenus, and help actions. Choose **None**, or **Default function** for an added button, to clear the shortcut. Assigning another function also replaces it. Leaving the area submenu without confirming preserves the previous choice.
- A shortcut selects an area; it does not start autofocus. Reassigning AF-ON therefore replaces its normal AF-ON action. To switch and focus only while a button is held, use [Hold: AF area + AF-ON](#hold-for-another-area-and-af-on--按住切换区域并对焦).
- The shortcut applies to photo live view on LCD and EVF. Menus, playback, the information display, magnified view, and movie mode retain their native button handling. Native AF availability rules still apply, including the focus-mode restrictions for pinpoint and dynamic-area AF.

- 各按键默认均**未分配**，可分别指定不同区域。
- 未分配时列表右侧显示 `--`；分配后显示所选区域的图标。自定义控制总览显示对应图标和区域名称。
- 列表保留原厂功能、子菜单和帮助入口，右侧滚动条提示列表位置。选择「无」或新增按键的「原厂功能」可取消快捷功能。重新分配其他原厂功能后，新分配生效。进入区域子页后直接返回不会更改设置。
- 此功能只切换区域，不启动自动对焦；把 AF-ON 改为此功能后，该键不再执行原来的 AF-ON 动作。如需仅在按住时切换并对焦，请使用[按住 AF 区域 + AF-ON](#hold-for-another-area-and-af-on--按住切换区域并对焦)。
- 适用于照片 LCD 和取景器取景。菜单、回放、参数信息页、放大取景及视频保留原厂按键行为。继续遵守原厂 AF 区域可用性规则，包括微点及动态区域与对焦模式之间的限制。

On the module card, `EXTENSIONS/AFAREA.CFG` stores the original five button assignments, `EXTENSIONS/AFKEYS.CFG` stores the playback, release mode, and delete assignments, and `EXTENSIONS/AFNAV.CFG` stores the multi-selector and OK assignments added in v0.38.0. Available targets include C1, C2, subject tracking, and the dedicated bird, aircraft, vehicle, and external AF areas.

原有五颗键的分配保存在加载卡的 `EXTENSIONS/AFAREA.CFG`，播放键、释放模式键和删除键的分配保存在 `EXTENSIONS/AFKEYS.CFG`。v0.38.0 新增的方向按钮和 OK 的分配保存在 `EXTENSIONS/AFNAV.CFG`。可分配的目标包括 C1、C2、对象跟踪及鸟类、飞机、车辆和外接识别的独立 AF 区域。

## Hold for another area and AF-ON / 按住切换区域并对焦

> Not tested on a camera yet. So far the compiled code has only run in an ARM emulator on a computer. 尚未经过实机验证。目前只在电脑上用 ARM 仿真运行过编译后的代码。

**Hold: AF area + AF-ON** is a second entry under **Press**. While the button is held, the camera uses the area chosen for that button and focuses as if AF-ON were pressed. On release it stops focusing and returns to the area you were using. For example, stay in Single-point AF and hold Fn1 for Auto-area AF (People).

- Choose one of the camera's own ten areas for each button. C1, C2, Subject tracking, and the bird, aircraft, vehicle, and external areas are not offered for holding yet. You can hold from any of them except Subject tracking, and they come back on release.
- Every Custom controls button except AF-ON can have this function. The **AF-ON button must keep its AF-ON function** in f2, because the hold uses the same function. If AF-ON is assigned to something else, the hold does nothing.
- It works in AF-S and AF-C, not in MF. Pinpoint needs AF-S and Dynamic-area needs AF-C. With the wrong focus mode the hold does nothing. It also does nothing while Auto capture or Pre-capture is on.
- You can take pictures while holding. The area does not change during an exposure, so a hold that starts during a burst takes effect after it, and a release during a burst stops focusing at once and restores the area after it.
- If you hold two such buttons, the one pressed last counts.
- Opening the MENU or switching to movie mode ends the hold. Press again to continue. The i menu, the information display, and playback only pause focusing, and the i menu shows the temporary area until you release the button and close it. Image review after a shot does not stop focusing. A new press during image review takes effect when live view is back, if you still hold the button.
- In magnified view a new press does nothing. If you zoom in during a hold and release the button there, focusing stops and your own area returns when the normal view is back.
- If you choose another area yourself during a hold, that choice stays after release.
- If the focus mode changes during a hold and your own Pinpoint or Dynamic area is no longer allowed, Single-point is selected.
- **Turning the camera off during a hold may leave the temporary area selected.** Release the button first and wait until the area has changed back.
- If your own area is an extension area and you press MENU during a hold, the AF-area menu shows the camera area behind it. Leave that menu without choosing an area to keep yours.
- While you hold an added button that has one of the camera's own functions, a hold on Fn1 may start only after you release that button.
- Trap focus started with AF-ON also starts with this function.
- If you switch to movie mode or turn the mode dial to or from U1, U2, or U3 during a hold, your own area returns when you go back to the mode you came from. **Go back before you turn the camera off**, or the temporary area may stay selected there.

**按住 AF 区域 + AF-ON** 是「按下」中的另一个项目。按住按键期间，相机使用为该键选择的区域，并像按下 AF-ON 一样对焦。松开后停止对焦，回到原来的区域。例如平时使用单点 AF，按住 Fn1 时使用自动区域 AF（人物）。

- 每个按键可选择相机自带的十个区域之一。C1、C2、主体跟踪以及鸟类、飞机、车辆和外接识别区域暂时不能作为按住时的区域。除主体跟踪外，可以从这些区域开始按住，松开后会恢复。
- 除 AF-ON 外，自定义控制中的按键都可以使用此功能。**AF-ON 键必须在 f2 中保留 AF-ON 功能**，因为按住时使用同一功能。如果 AF-ON 已改为其他功能，按住不起作用。
- 适用于 AF-S 和 AF-C，不适用于 MF。微点需要 AF-S，动态区域需要 AF-C。对焦模式不符时按住不起作用。自动拍摄或预拍摄开启时，按住也不起作用。
- 按住时可以拍摄。曝光过程中不会切换区域：连拍中开始按住，会在连拍结束后生效；连拍中松开，会立即停止对焦，并在连拍结束后恢复区域。
- 同时按住两个这样的按键时，以最后按下的为准。
- 按 MENU 打开菜单或切换到视频模式会结束按住，需要重新按下。i 菜单、信息显示和回放只会暂停对焦；松开按键并关闭 i 菜单之前，i 菜单显示临时区域。拍摄后的照片查看不会停止对焦。在照片查看期间新按下并保持按住，会在回到取景后生效。
- 放大显示时按下不起作用。如果按住期间放大显示并在那里松开，会停止对焦，回到正常显示后恢复原来的区域。
- 按住期间自行选择的其他区域，松开后会保留。
- 如果按住期间对焦模式改变，原来的微点或动态区域不再可用，则改为单点。
- **按住时关闭相机，可能会保留临时区域。** 请先松开按键，等区域恢复后再关机。
- 如果原来使用扩展区域，并在按住时按 MENU，AF 区域菜单会显示它所基于的相机区域。不选择任何区域直接退出，即可保留原来的区域。
- 按住设有相机原厂功能的新增按键时，Fn1 的按住功能可能要等松开该键后才开始。
- 设为由 AF-ON 启动的陷阱对焦，也会由此功能启动。
- 按住时切换到视频模式，或把模式拨盘转到 U1、U2、U3 或从这些档位转出，原来的区域会在回到原模式时恢复。**请先回到原模式再关机**，否则那里可能会保留临时区域。

Assignments are stored in `EXTENSIONS/AFHOLD.CFG`. 分配保存在 `EXTENSIONS/AFHOLD.CFG`。

## Verification / 验证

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
