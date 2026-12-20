# 主体识别 AF 防遮挡 / Subject AF occlusion guard

## 中文

从 v0.39.0 起，在 **照片拍摄菜单 → 主体识别 AF 防遮挡** 中选择 **ON** 或 **OFF**。默认 **OFF**，已保存的选择保持不变。此功能需要 `1.70-r5` 宿主。设置保存在加载主模块的卡上，文件为 `EXTENSIONS/AFSHIELD.CFG`，支持 U1、U2、U3。

选择照片 **AF-S** 或 **AF-C**，再选择带主体识别的**宽区域 AF**（含 C1、C2）或**自动区域 AF**。支持人物、动物、鸟类、飞机、车辆及 USB 外接识别。普通区域、手动指定的主体跟踪和视频不受影响。

- **ON** 时，树枝、栏杆等前景进入小框，相机会核对主体内部多个测距格的读数。扩展保留当前主体和选眼偏好，结合画面纹理及最近的可靠读数，必要时改用本帧另一个可信测距格。AF-C 也会在连续画面中复核短暂被挡住的主体。
- **OFF** 时，扩展停止遮挡分析和测距改选。主体识别、选眼及宽区域鸟类 AF-C 的鸟头位置复核继续工作。

主体很小或被完全遮住时，可能没有其他可靠测距格。取景框变绿或回放显示小框都不能保证主体清晰，建议放大照片确认。此开关与「遮挡后找回主体」分别控制不同功能。

如需比较耗时，在 **设定菜单 → 导出日志** 后查看 `[subject_af_timing]`。前缀 `afs_` 和 `afc_` 分别对应两种对焦模式。`model_avg_us` 是单次遮挡判断的平均耗时，`extra_avg_us` 是原厂选点后扩展处理的平均耗时。两者在不同任务中执行，单位为微秒。计数从开机累计，关闭不会清零。

## English

Starting with v0.39.0, choose **Photo shooting menu → Subject AF occlusion guard → ON** or **OFF**. The default is **OFF**. Existing saved choices are preserved. The guard requires host `1.70-r5`. Its setting is stored in `EXTENSIONS/AFSHIELD.CFG` on the card that loaded the main module and supports U1, U2 and U3.

Use **AF-S** or **AF-C** in photo mode with subject detection in **Wide-area AF** (including C1 and C2) or **Auto-area AF**. Supported subjects include people, animals, birds, aircraft, vehicles and USB detections. Plain AF areas, manually initiated subject tracking and video are unaffected.

- **ON** checks several phase-detection samples within the subject when a foreground object such as a branch or railing crosses the box. The guard keeps the selected subject and eye preference. It uses image detail and recent reliable readings to decide whether another sample in the current frame is more reliable. AF-C also checks consecutive frames during brief obstructions.
- **OFF** skips occlusion analysis and leaves phase selection to the camera. Subject detection, eye selection and live bird-head checks in wide-area AF-C remain active.

Very small or fully obscured subjects may offer no reliable alternative sample. Zoom in to check sharpness even if the box turns green or playback shows a small focus box. Reacquisition after occlusion has its own setting.

For timing, choose **Setup menu → Export log** and find `[subject_af_timing]`. The `afs_` and `afc_` prefixes identify the focus mode. The `model_avg_us` and `extra_avg_us` fields report average occlusion analysis and additional phase selection times in microseconds. They run in separate tasks. Counters accumulate from startup and persist when you turn the guard off.

## 版本更新 / Version history

### v0.39.0

- 照片拍摄菜单新增「主体识别 AF 防遮挡」，默认关闭。在 `1.70-r5` 上开启后，AF-S 和 AF-C 会核对主体内的测距点，减少前景遮挡物对对焦的干扰。
- Added Subject AF occlusion guard to the Photo Shooting Menu, off by default. When enabled on host `1.70-r5`, AF-S and AF-C compare phase samples within the subject to reduce interference from foreground objects.
