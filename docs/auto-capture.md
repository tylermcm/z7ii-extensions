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

开启的条件必须同时满足，并且连续两帧满足才会拍摄。一组拍完后等待所选时间，条件仍满足时再拍下一组。主体检测和运动都关闭时无法开启。

使用方法：

1. 照片 AF 区域选择自动区域 AF 或宽区域 AF，主体检测选择人物或动物，或使用带鸟类、飞机、车辆检测的自定义宽区域 AF。自动拍摄读取的就是这些识别结果，其他 AF 区域模式没有识别帧，不会拍摄。
2. 建议：开启静音拍摄或使用连拍模式、关闭照片拍摄后的图像查看，并把待机定时器设长一些。
3. 在菜单中把「自动拍摄」设为 ON，然后回到取景画面。取景画面显示带「A」的状态图标。
4. 回到取景画面 1 秒后，按任意按键、半按快门或按 AF-ON 立即关闭自动拍摄，正在进行的一组也会停止。打开菜单或播放时从不拍摄。

设置保存在模块加载卡的 `EXTENSIONS/AUTOCAP.CFG`（FAT32 为 `Z72EXT/`）。开启状态不保存。自动拍摄开启期间陷阱对焦、预拍摄和像素变化拍摄暂停；快门由陷阱对焦的释放流程完成。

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

Every criterion that is on must be met, on two frames in a row. After a burst, Auto capture waits for the chosen time and fires again if the criteria are still met. It cannot be turned on with both Subject detection and Motion off.

How to use it:

1. Set photo AF-area mode to Auto-area AF or Wide-area AF with subject detection for people or animals, or use a custom wide-area preset with bird, aircraft or vehicle detection. Auto capture reads those recognition results; other AF-area modes have no recognition frames and never fire.
2. Recommended: silent photography or a continuous release mode, image review off, and a long standby timer.
3. Set **Auto capture** to ON in the menu and return to live view. A status icon (an A inside focus brackets) shows while it is on.
4. One second after live view returns, any button, a half-press of the shutter-release button, or AF-ON turns Auto capture off at once and stops a burst in progress. It never fires while a menu or playback is open.

These settings are saved in `EXTENSIONS/AUTOCAP.CFG` on the module card (`Z72EXT/` on FAT32). The ON state is not saved. While Auto capture is on, trap focus, pre-capture and pixel shift pause; releases go through trap focus's release path.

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

Safety: the armed state lives in RAM only. Releases need photo live view with no menu, playback or image review, and the native capture phase idle. Disarming cancels the remaining shots of a burst; a shot already started still completes.
