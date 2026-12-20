# 自动拍摄

简体中文 | [English](#english)

在照片拍摄菜单的「像素变化拍摄」之后打开「自动拍摄」（与 Z 8／Z 9 的位置相同）。开启后，相机在画面中出现符合条件的主体或运动时自动连拍，适合把相机架在三脚架上等待野生动物或运动主体。

| 设置         | 选项                                                                                       |
| ------------ | ------------------------------------------------------------------------------------------ |
| 自动拍摄     | OFF（默认）、ON。每次开机都是 OFF                                                          |
| 主体检测     | 关闭、1（画面的 2.5%）（默认）、2（5%）、3（10%）、4（15%）、5（20%）                      |
| 运动         | 关闭（默认）、任意方向、向左、向右、向上、向下移动                                         |
| 运动速度     | 1（约 5 秒穿过画面）至 5（约 1 秒穿过画面），默认 3                                        |
| 目标区域     | 全画面（默认）、中央 1/2、中央 1/3                                                         |
| 每次拍摄张数 | 1、2、3（默认）、4、5、10、20                                                              |
| 拍摄后等待   | 0 秒、2 秒、5 秒（默认）、10 秒、30 秒、1 分钟、5 分钟                                     |
| 未合焦时     | 不拍摄（默认）、仍然拍摄                                                                   |

开启的条件必须同时满足，并且连续两帧满足才会拍摄。与 Z 9 一样先对焦再拍摄：条件第一次满足时，模块同时按下 AF-ON 和半按快门，相机用当前 AF 区域模式对主体对焦；相机报告合焦后才开始连拍。500 毫秒内未合焦时，按「未合焦时」的设置不拍摄（1 秒后重新检测）或仍然拍摄。连拍期间保持 AF-ON 和半按，AF-C 在每张之间继续追踪；连拍结束、条件消失或暂停时松开。因为对焦由 AF-ON 启动，自定义设定 a「AF 启动」设为「仅 AF-ON」（半按快门不对焦）时也能对焦，快门仍由半按和完全按下释放。AF-ON 按钮需保持默认的 AF-ON 功能；如果在自定义控制中把它改为其他功能（例如 AF 锁定），模块按下时会执行那个功能，可能无法合焦。AF-C 最合适；AF-S 每组只对焦一次；MF 下只有主体处于对焦距离时相机才报告合焦。模块不会改变对焦模式。一组拍完后等待所选时间，条件仍满足时再拍下一组。主体检测和运动都关闭时无法开启。

使用方法：

1. 照片 AF 区域选择自动区域 AF 或宽区域 AF，主体检测选择人物或动物，或使用带鸟类、飞机、车辆检测的自定义宽区域 AF。自动拍摄读取的就是这些识别结果，其他 AF 区域模式没有识别帧，不会拍摄。
2. 建议：开启静音拍摄或使用连拍模式、关闭照片拍摄后的图像查看，并把待机定时器设长一些。
3. 在菜单中选择「自动拍摄」>「开启」，用任意方式退出菜单。取景画面显示带「A」的状态图标。
4. 自动拍摄像一个模式一样保持开启，直到在菜单中选择「关闭」或关机。按键、半按快门、AF-ON、菜单和播放都不会关闭它。
5. 打开菜单、播放、图像查看、信息或 i 菜单，或者正在拍摄时，自动拍摄暂停，不会拍摄。按住半按快门或 AF-ON 时也暂停，方便手动拍摄。回到空闲的取景画面约 1 秒后恢复检测，并重新开始两帧确认和运动记录，因此从菜单返回不会误触发。

上机试拍可先选 AF-C 和自动区域 AF（人物），把主体检测设为 1、运动关闭、目标区域设为全画面。开启自动拍摄并退出菜单，等约 1 秒后让人物入画。等待时松开快门和 AF-ON，让相机自动启动对焦。手动半按、全按或按 AF-ON 会取消本组剩余的自动张数，已经开始的曝光会完成。

设置保存在模块加载卡的 `EXTENSIONS/AUTOCAP.CFG`（FAT32 为 `Z72EXT/`）。开启状态不保存。自动拍摄开启期间陷阱对焦暂停；预拍摄和像素变化拍摄由按键启动，启动时自动拍摄暂停。快门由陷阱对焦的释放流程完成。只在对焦和连拍期间占用快门，因此等待时也能屏幕截图。

在任一自动拍摄菜单行或选项页按帮助（?）按钮，可查看该行的原厂样式帮助（[菜单帮助](menu-help.md)）。

![自动拍摄开启时的取景画面，i 按钮上方显示「A」状态图标 / Live view with Auto capture on, the A status icon above i](images/auto-capture-live-view.jpg)

感谢 [tylermcm](https://github.com/tylermcm) 贡献「自动拍摄」。 [PR #15](https://github.com/JKWTCN/z7ii-extensions/pull/15)

## 设计

| Z 9 条件           | 本相机                                         | 实现                                                                                   |
| ------------------ | ---------------------------------------------- | -------------------------------------------------------------------------------------- |
| 主体检测（类型）   | 跟随当前 AF 区域的主体检测设置                 | 原厂人物／动物识别，或本模块的鸟类、飞机、车辆检测，在识别关联步骤读取候选框           |
| 主体检测（大小）   | 1–5，与 Z 9 相同的画面比例                     | 候选框面积除以 384×256 识别帧面积                                                      |
| 运动（方向、速度） | 任意／左／右／上／下，速度 1–5                 | 识别帧 24×16 格亮度差，扣除整体亮度变化；变化格重心在 150–600 毫秒内的位移换算速度     |
| 距离范围           | 暂不支持                                       | 尚未找到镜头对焦距离的可靠来源，需要实机研究                                           |
| 目标区域（对焦点） | 全画面、中央 1/2、中央 1/3                     | 主体中心或变化格中心须在区域内；逐点编辑留待以后                                       |
| 拍摄设置           | 每次张数、拍摄后等待                           | 沿用相机当前释放模式；不支持录制时长和定时计划                                         |

画面超过一半的格子同时变化视为相机移动或曝光跳变，不算运动。

## English

At the Photo Shooting Menu, open **Auto capture** right after **Pixel shift shooting** (where the Z 8 and Z 9 have it). While it is on, the camera fires bursts by itself when a subject or movement meets the chosen criteria, for example with the camera on a tripod waiting for wildlife.

| Setting             | Options                                                                          |
| ------------------- | -------------------------------------------------------------------------------- |
| Auto capture        | OFF (default), ON. Every power-on starts at OFF                                  |
| Subject detection   | OFF, 1 (2.5% of frame, default), 2 (5%), 3 (10%), 4 (15%), 5 (20%)               |
| Motion              | OFF (default), Any direction, Moving left, right, up or down                     |
| Motion speed        | 1 (about 5 s across the frame) to 5 (about 1 s across), default 3                |
| Target area         | Full frame (default), Center 1/2, Center 1/3                                     |
| Shots per trigger   | 1, 2, 3 (default), 4, 5, 10, 20                                                  |
| Wait after shooting | 0 s, 2 s, 5 s (default), 10 s, 30 s, 1 min, 5 min                                |
| If not in focus     | Skip the burst (default), Fire anyway                                            |

Every criterion that is on must be met, on two frames in a row. Like the Z 9, it focuses first: when the criteria are first met, the module presses AF-ON and half-presses the shutter so the camera focuses on the subject with the current AF-area mode, and the burst starts once the camera reports focus. If focus does not come within 500 ms, **If not in focus** decides: skip (watch again after 1 s) or fire anyway. AF-ON and the half-press are held through the burst so AF-C keeps tracking between shots, and released after the burst, when the criteria drop, or on any pause. Because AF-ON starts focus, this works when Custom Setting a "AF activation" is set to AF-ON only (no focus on a half-press); the shutter is still released by the half-press and full press. The AF-ON button must keep its default AF-ON role: if Custom controls give it another role (AF lock, for example), the module's press does that instead and focus may never come. AF-C works best; AF-S focuses once per burst; in MF the camera reports focus only when the subject is at the focus distance. The module never changes the focus mode. After a burst, Auto capture waits for the chosen time and fires again if the criteria are still met. It cannot be turned on with both Subject detection and Motion off.

How to use it:

1. Set photo AF-area mode to Auto-area AF or Wide-area AF with subject detection for people or animals, or use a custom wide-area preset with bird, aircraft or vehicle detection. Auto capture reads those recognition results; other AF-area modes have no recognition frames and never fire.
2. Recommended: silent photography or a continuous release mode, image review off, and a long standby timer.
3. In the menu choose **Auto capture** > **Enable** and leave the menu any way you like. A status icon (an A inside focus brackets) shows while it is on.
4. Auto capture stays on like a mode until you choose **Disable** in the menu or turn the camera off. Buttons, a half-press, AF-ON, menus and playback do not turn it off.
5. It pauses (no shots) while a menu, playback, image review, the info display or the i menu is open, and while a picture is being taken. Holding the shutter-release button halfway or AF-ON also pauses it, so you can shoot by hand. It starts watching again about 1 s after idle live view returns, with the two-frame confirmation and motion history started over, so coming back from a menu cannot cause a false trigger.

For a first test, choose AF-C and Auto-area AF (people), then set Subject detection to 1, Motion to OFF, and Target area to Full frame. Enable Auto capture, leave the menu, and wait about one second before a person enters the frame. Keep your hands off the shutter-release and AF-ON buttons so the camera can start focusing on its own. A physical half-press, full-press, or AF-ON press cancels the remaining automatic shots in the burst. Any exposure already started completes.

These settings are saved in `EXTENSIONS/AUTOCAP.CFG` on the module card (`Z72EXT/` on FAT32). The ON state is not saved. While Auto capture is on, trap focus pauses; pre-capture and pixel shift start from a button press, which pauses Auto capture. Releases go through trap focus's release path. It holds the shutter only while focusing and shooting, so screen capture works while it waits.

Press the help (?) button on any Auto capture row or choice page for that row's help in Nikon's help style ([Menu help](menu-help.md)).

![Live view with Auto capture on, the A status icon above i](images/auto-capture-live-view.jpg)

Thanks to [tylermcm](https://github.com/tylermcm) for contributing Auto capture. [PR #15](https://github.com/JKWTCN/z7ii-extensions/pull/15)

## Design

| Z 9 criterion                | This camera                                           | How it is sensed                                                                                                         |
| ---------------------------- | ----------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------ |
| Subject detection (type)     | Follows the current AF-area subject detection         | Nikon's people/animal recognition, or this module's bird, aircraft and vehicle detectors, read at the association step |
| Subject detection (size)     | 1-5, the Z 9's frame percentages                      | Candidate box area over the 384 x 256 recognition frame                                                                  |
| Motion (direction and speed) | Any, left, right, up, down; speed 1-5                 | Brightness change in a 24 x 16 cell grid of the recognition frame, minus the global change; centroid shift over 150-600 ms |
| Distance range               | Not yet                                               | No reliable lens focus distance source found yet; needs camera research                                                  |
| Target area (focus points)   | Full frame, Center 1/2, Center 1/3                    | The subject center or change centroid must be inside; per-point editing later                                           |
| Capture settings             | Shots per trigger, wait after shooting                | Uses the camera's current release mode; no recording time or schedule                                                    |

When more than half of the target area changes at once, Auto capture treats it as camera movement or an exposure jump, not motion.

Safety: the on state lives in RAM only, and only the menu turns it off (Disable, or a setting change that leaves no criterion). Releases need photo live view with no menu, playback or image review, and the native capture phase idle. Turning it off cancels the remaining shots of a burst; a shot already started still completes.

Diagnostics (Setup > Export log, section `auto_capture`): frames, subject and motion frames, triggers, focus waits and results, frames spent focusing and how many of them had the module's AF-ON down (`focus_frames`, `focus_afon_frames`), the current pause, pause counts by reason (view, held button, capture, frame gap), resumes, arms, disarms and the last disarm reason (1 menu, 4 settings).

## 实机测试 / Camera testing

Z 7II C 1.70 实机测试五轮：主体大小、运动方向和速度、目标区域、张数和等待均按设置触发；开启后保持到菜单关闭，菜单、播放和按住按键只暂停；「AF 启动」为「仅 AF-ON」时先对焦再拍摄正常（8 次对焦等待 7 次合焦、0 次超时，7 次触发）。状态图标改到 i 按钮上方后，对焦时不再被遮挡或闪烁（实机确认）。

Tested on a Z 7II with C 1.70 over five builds: subject size, motion direction and speed, target area, shot count and wait all trigger as set; it stays on until Disable in the menu, and menus, playback and held buttons only pause it; with AF activation set to AF-ON only, focus first works (8 focus waits, 7 in focus, 0 timeouts, 7 triggers). With the status icons moved above i, they stay whole and steady while AF runs (camera-checked).

在 v0.37.0 组合包的 Z 7 II 实机复测中，确认 AF-C 下相机会自行启动对焦。「未合焦时」选「仍然拍摄」时，确认可触发快门。

With the v0.37.0 combined module on a Z 7 II, Auto capture started AF-C without a button press. The shutter also fired with **If not in focus** set to **Fire anyway**.

![自动拍摄开启时的鸟类取景，i 按钮上方显示「A」状态图标 / Bird in live view with Auto capture enabled and the A status icon above i](images/auto-capture-z72s0036.png)

## 版本更新 / Version history

### v0.37.0

- 照片拍摄菜单新增「自动拍摄」。相机可根据主体大小或运动方向和速度自动对焦并连拍。启用后，取景画面显示「A」图标。
- Added Auto capture to the Photo Shooting Menu. The camera can focus and shoot bursts based on subject size or the direction and speed of motion. An A icon appears in live view when Auto capture is enabled.
- 半按或全按快门、按住 AF-ON 时，自动拍摄暂停，优先响应手动操作。
- Auto capture pauses while you press the shutter-release button halfway or all the way down or hold AF-ON.

### 测试版本 / Test builds (before v0.37.0)

#### build 05

- 状态图标不再闪烁：只在图标区域确实被覆盖（像素变化）时重绘，不再在对焦期间每帧重绘。
- The status icon no longer flashes: it is repainted only when its pixels were actually overwritten, not on every pass while AF runs.

#### build 04

- 先对焦改为同时按下 AF-ON 和半按快门，「AF 启动」设为「仅 AF-ON」时也能对焦；按下 AF-ON 或半按对焦期间状态图标持续重绘，不再被对焦框遮住。
- Focus first now presses AF-ON as well as the half-press, so it focuses when AF activation is AF-ON only. Status icons keep repainting while AF runs (half-press or AF-ON), so the AF display no longer covers them.

#### build 03

- 先对焦再拍摄，新增「未合焦时」设置；DISP 切换后状态图标立即重绘。
- Focus first, then fire, with the new If not in focus setting. Status icons repaint right after a DISP page change.

#### build 02

- 开启后保持开启，只有菜单中的「关闭」才会关闭；按键、半按快门、AF-ON、菜单和播放改为暂停，返回空闲取景 1 秒后恢复。
- Stays on until Disable in the menu. Buttons, half-press, AF-ON, menus and playback now pause it; watching resumes 1 s after idle live view returns.

#### build 01

- 首个实机测试版本：所有触发条件实机通过，但任何按键都会关闭自动拍摄。
- First camera test: every trigger criterion worked; any button turned Auto capture off.
