# 照片 f2 按钮自定义

视频按键请在[视频 g2 自定义控制](g2-custom-controls.md)中单独设置。 [Movie g2 controls](g2-custom-controls.md#english) use separate assignments.

v0.38.0 在照片模式的「自定义设定菜单 → f2 自定义控制」中加入上、下、左、右四个方向按钮和 OK 按钮。右侧图块显示每个按键的当前分配，左侧机身示意图用黄色标出所选按键的位置。播放键、释放模式键和删除键从 v0.33.0 起已可分配。

## 使用方法

总览左侧的按钮名称和功能说明过长时会自动换成两行。切换按钮时，原来的两行文字会一起清除，右侧图标保持完整。

1. 在照片 f2 总览点按图块，或用方向键选中按键后按 OK，打开对应的分配页。
2. 在「按下」中可以选择 AF-ON、曝光锁定或播放等功能。在「按住转拨盘」中可以选择白平衡、对焦模式／AF 区域模式等功能。每颗按键单独保存一项分配。
3. 按 OK 保存并返回 f2 总览，焦点停在刚设置的按键。缩放、评级和同步释放会先打开参数页，确认参数后返回总览。取消保留原分配。
4. 照片取景中按下按键，或按住按键转动拨盘，执行对应功能。镜头和拍摄状态仍决定原厂功能何时可用。

新增按键默认执行原厂动作。选「原厂功能」可恢复默认，选「无」可取消该键在适用拍摄场景中的动作。方向按钮和 OK 的自定义只在照片取景中生效，菜单和回放仍可使用它们导航。若为删除键分配「保护」或「评级」，回放时该键执行所选功能。

新增按键也支持 AF 区域快捷切换、循环切换 AF 区域模式、按住 AF 区域 + AF-ON 和构图辅助。Fn1、Fn2 等支持「释放模式」分配，也可使用各自列表中的「播放」选项。 [AF 区域快捷切换](af-area-shortcut.md) · [构图辅助](composition-reference.md)

从 v0.47.0 起，照片 f2 的按键也可分配「循环切换主体识别」，每颗键单独勾选。 [操作与实机截图](af-area-shortcut.md#subject-cycle)

Fn1、Fn2、AF-ON、辅助选择器中央、录像键、四个方向按钮和 OK 可在「按下」中分配「屏幕截图」。 [屏幕截图](screen-capture.md)

从 v0.43.0 起，这些按键也可在「按下」中分配「切换对焦旋向（长按）」。使用非 CPU 镜头正常取景时，按住约 0.6 秒即可切换旋向。 [非 CPU 镜头合焦辅助](non-cpu-focus-assist.md#v0430)

从 v0.44.0 起，照片 f2 中可单独分配按下动作的 13 个机身按键都支持此动作。原厂按键包括 Fn1、Fn2、AF-ON、副选择器中央和录像键。扩展按键包括删除键、播放键、释放模式键、多重选择器的四个方向键和 OK 键。

v0.43.0 在「按下」中新增「方向键（上／下／左／右）」。例如可把 Fn1 分配为「方向键（左）」。在宽区域 AF（L）和自定义 C1／C2 中，这些分配跟随「宽区域主体切换」开关，可移动对焦区域或切换主体。 [多主体识别框与宽区域主体切换](subject-af-multiple-boxes.md)

按键分配保存在实际加载主模块的卡上。方向按钮和 OK 的原厂功能分配使用 `NAVKEYS.CFG`，播放键、释放模式键和删除键的原厂功能分配使用 `FNKEYS.CFG`，播放和释放模式快捷分配使用 `F2KEYS.CFG`。已有分配可以继续使用。

从 v0.33.1 起，保留照片 f2 按键分配时，也可以在实时取景后开启并保存[视频慢门](movie-slow-shutter.md#v0331)。

## 对焦模式切换与白框回中

v0.46.0 新增两项照片取景操作，已通过 Z 7II 实机验证。

**一键切换 AF-S 和 AF-C**。进入「自定义设定菜单 → f2 自定义控制」，选择按键，在「按下」中选「切换 AF-S/AF-C」，按 OK 保存。13 个可分配按下动作的机身按键都支持这项功能，包括四个方向键和 OK。每按一次切换一次，按住不连跳，MF 下保持手动对焦。分配保存在模块加载卡的 `EXTENSIONS/AFTOGGLE.CFG`，FAT32 卡使用 `Z72EXT` 目录。

![照片 f2 的 Fn2 按钮已勾选「切换 AF-S/AF-C」](images/z7ii-f2-af-mode-toggle-zh-cn.png)

**用摇杆让白框回中**。将「f2 自定义控制 → 副选择器中央」设为原厂「选择中央对焦点」。想同时使用两项功能，可把模式切换分配给上图的 Fn2。

在自动区域 AF 下，按摇杆中央可调出白色跟踪框。用 OK 调出的白框也可用摇杆回中。白框可移动时，按摇杆中央回中，再按仍保留白框。按减号键 **W（Q）** 退出。已锁定的主体不会被强制移到中央。单点和宽区域 AF 沿用原厂回中操作。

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

Long button names and assignments wrap onto two lines in the left column. Selecting another button clears both lines and leaves the icons on the right intact.

1. Tap a tile in the photo f2 overview to open its assignment page. You can also select a button with the multi-selector and press **OK**. The **Press** and **Hold + turn command dials** sections contain the original Fn1/Fn2 options. Each button stores one assignment.
2. Press **OK** to save and return to the f2 overview with the same button selected. Zoom, rating, and synchronized release open an options page first. Confirm the parameter to save or go back to keep the current assignment.
3. Use **Default function** to restore the button's original behavior. Multi-selector and OK assignments apply in photo live view. These controls continue to navigate menus and playback.

The added buttons also support AF-area shortcuts, **Cycle AF-area mode**, **Hold: AF area + AF-ON** and Composition reference. [AF-area shortcuts](af-area-shortcut.md) · [Composition reference](composition-reference.md#english)

Starting with v0.47.0, photo f2 buttons can also use **Cycle subject detection**, with a separate checklist for each button. [Instructions and camera screenshots](af-area-shortcut.md#subject-cycle-english)

Fn1, Fn2, AF-ON, the sub-selector center, the movie-record button, the four multi-selector directions, and OK can be assigned **Screen capture** under **Press**. [Screen capture](screen-capture.md#english)

Starting with v0.43.0, these controls can also be assigned **Toggle focus direction (hold)** under **Press**. Hold the assigned control for about 0.6 seconds in normal live view with a non-CPU lens to switch directions. [Non-CPU lens focus assist](non-cpu-focus-assist.md#english)

Starting with v0.44.0, all 13 body buttons with individual press assignments in photo f2 support this action. The five stock assignments are Fn1, Fn2, AF-ON, sub-selector center, and Movie record. The eight extension assignments are Delete, Playback, Release mode, the four multi-selector directions, and OK.

v0.43.0 adds **Direction key (up/down/left/right)** under **Press**. For example, assign **Direction key (left)** to Fn1. In Wide-area AF (L), C1, and C2, these assignments move the focus area or select a subject according to **Wide-area subject switching**. [Multiple subject detection boxes](subject-af-multiple-boxes.md#english)

Assignments are saved on the card that loaded the module. Native assignments for the multi-selector and OK use `NAVKEYS.CFG`. Native assignments for the playback, release mode, and delete buttons use `FNKEYS.CFG`. Playback and release mode shortcuts use `F2KEYS.CFG`. Existing assignments carry over. [On-camera screenshots](#实机照片)

Starting with v0.33.1, you can keep your photo f2 assignments and turn on [Extended shutter speeds (mode M)](movie-slow-shutter.md#v0331) after entering live view.

### AF-S/AF-C toggle and tracking frame

In photo **f2 Custom controls**, choose a button and select **Press → Toggle AF-S/AF-C**. All 13 assignable buttons support this action, including OK and the four multi-selector directions. Each press switches between AF-S and AF-C. Holding the button does not repeat the action. Manual focus is unchanged. The assignment is saved in `EXTENSIONS/AFTOGGLE.CFG` on the module card (`Z72EXT` on FAT32).

To use both shortcuts, assign the toggle to [Fn2 as shown above](#对焦模式切换与白框回中) and set **Sub-selector center → Select center focus point**. In Auto-area AF, press the center of the sub-selector to bring up the white tracking frame. If you moved the frame after opening it with OK or the sub-selector, press the sub-selector center to recenter it. Pressing again leaves it visible. Press **W (Q)** to exit. A locked subject stays tracked. Single-point and wide-area AF retain their normal centering behavior.

## 版本更新 / Version history

### v0.49.0

- 修复切换照片和视频模式时，机身读取 f2 按键分配可能卡死的问题。请将同一版本的四个 BIN 一起更新到模块加载卡，已有按键分配可继续使用。已通过 Z 7II 1.70-r5.1 实机验证。 [卡载模块安装](card-installation.md)
- Fixed a freeze that could occur when the camera read f2 button assignments while switching between photo and movie modes. Update all four BIN files together on the module card. Existing button assignments carry over. Verified on a Z 7II running 1.70-r5.1. [Card installation](card-installation.md#english)

### v0.47.0

- 修复照片 f2 总览的触摸错位。点按图块会高亮该按键并打开对应的分配页。已通过 Z 7 II 实机验证。
- Fixed touch selection in the photo f2 overview. Tapping a tile highlights that button and opens its assignment page. Verified on a Z 7 II.

### v0.46.0

- 新增「切换 AF-S/AF-C」。自动区域 AF 下，「选择中央对焦点」可用摇杆中央调出白框或将白框移回中央。 [操作与实机截图](#对焦模式切换与白框回中)
- Added **Toggle AF-S/AF-C**. In Auto-area AF, **Select center focus point** now brings up or recenters the tracking frame. [Instructions](#af-saf-c-toggle-and-tracking-frame)

- 镜头控制环不可分配时，照片 f2 总览会同时隐藏控制环图标及其分配状态，避免在 L-Fn 与播放键图标之间留下白线。
- When the lens control ring is unavailable for assignment, the photo f2 overview now hides both the ring icon and its assignment to prevent a white line between the L-Fn and playback icons.

### v0.45.0

- 照片 f2 总览的长文字可在左栏分两行显示。已在 Z 7 II 上验证切换长短文字时的重绘，ARM 回放覆盖 36 种语言。 [PR #53](https://github.com/JKWTCN/z7ii-extensions/pull/53)
- Long labels in the photo f2 overview can now use two lines. Redrawing long and short labels was verified on a Z 7 II. ARM replay covered 36 languages.

### v0.44.0

- 「切换对焦旋向（长按）」支持照片 f2 中可分配按下动作的全部 13 个机身按键，涵盖 5 个原厂按键和 8 个扩展按键。删除键、播放键和释放模式键已通过 Z 7 II 实机验证。 [#33](https://github.com/JKWTCN/z7ii-extensions/issues/33)
- 补全简体中文「方向键（上／下／左／右）」的「键」字。
- **Toggle focus direction (hold)** is available for all 13 body buttons with individual press assignments in photo f2, covering five stock and eight extension assignments. Delete, Playback, and Release mode were verified on a Z 7 II. [#33](https://github.com/JKWTCN/z7ii-extensions/issues/33)
- Restored the missing character in the Simplified Chinese labels for the four direction assignments.

### v0.43.0

- 修复照片 f2 总览中长说明覆盖按键图标、切换按键后留下残字的问题。超宽的标题或说明显示 `--`。
- 修复照片 f2 总览有时按 OK 无法打开按键分配页的问题。两项修复均已通过 Z 7 II 实机验证。
- Fixed long labels overlapping button icons and leaving stray text after changing the selection in the photo f2 overview. Titles and descriptions that exceed the available width display `--`.
- Fixed an issue where pressing OK in the photo f2 overview could fail to open a button’s assignment page. Both fixes were verified on a Z 7 II.
- 修复照片 f2 按键分配页无法上下滑动翻页的问题。已在 Z 7 II 上验证「副选择器中央」和「方向按钮（左）」。
- Fixed vertical swipe scrolling in photo f2 assignment lists. Verified on a Z 7 II for **Sub-selector center** and **Left button**.

### v0.42.0

- 修复照片 f2 中播放键与释放模式键互换后分配可能不生效，以及在释放模式选择页再次按播放键时误进入回放的问题。已通过 Z 7 II 实机验证。
- Fixed the Playback and Release mode button swap in photo f2, including an issue where pressing the Playback button again while the release mode selector was open could start playback. Verified on a Z 7 II.
- 修复删除键分配为「选择影像区域」时拨盘误调曝光、松键后调整界面可能停留的问题。已在 Z 7 II 上确认，按住删除键时前后拨盘都能切换画幅，松手后退出调整。 [#34](https://github.com/JKWTCN/z7ii-extensions/issues/34)
- Fixed a Delete button issue where **Choose image area** could change exposure or stay active after release. Z 7 II testing confirmed that both command dials change the image area while the button is held and that the adjustment closes on release. [#34](https://github.com/JKWTCN/z7ii-extensions/issues/34)
- 修复扩展按键分配为「我的菜单」或「访问我的菜单中的首项」时，在照片取景中按键无响应的问题。 [#37](https://github.com/JKWTCN/z7ii-extensions/issues/37)
- Fixed **My Menu** and **Access top item in My Menu** assignments on extended buttons that failed to respond in photo live view. [#37](https://github.com/JKWTCN/z7ii-extensions/issues/37)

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
