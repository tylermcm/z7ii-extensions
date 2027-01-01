# 主体识别 AF 防遮挡 / Subject AF occlusion guard

## 中文

从 v0.39.0 起，在 **照片拍摄菜单 → 主体识别 AF 防遮挡** 中选择 **ON** 或 **OFF**。默认 **OFF**，已保存的选择保持不变。此功能需要 `1.70-r5.1` 或 `1.70-r5` 宿主。设置保存在加载主模块的卡上，文件为 `EXTENSIONS/AFSHIELD.CFG`，支持 U1、U2、U3。

选择照片 **AF-S** 或 **AF-C**，再选择带主体识别的**宽区域 AF**（含 C1、C2）或**自动区域 AF**。支持人物、动物、鸟类、飞机、车辆及 USB 外接识别。普通区域和手动指定的主体跟踪不使用防遮挡。

从 v0.47.0 起，视频拍摄菜单也提供此开关，与照片菜单共用设置。支持视频 AF-S、AF-C 和 AF-F。半按快门锁定 AF-F 时，防遮挡暂停改选测距点。

- **ON** 时，树枝、栏杆等前景进入小框，相机会核对主体内部多个测距格的读数。扩展保留当前主体和选眼偏好，结合画面纹理及最近的可靠读数，必要时改用本帧另一个可信测距格。AF-C 也会在连续画面中复核短暂被挡住的主体。
- **OFF** 时，扩展停止遮挡分析和测距改选。主体识别、选眼及宽区域鸟类 AF-C 的鸟头位置复核继续工作。

主体很小或被完全遮住时，可能没有其他可靠测距格。取景框变绿或回放显示小框都不能保证主体清晰，建议放大照片确认。此开关与「遮挡后找回主体」分别控制不同功能。

如需比较耗时，在 **设定菜单 → 导出日志** 后查看 `[subject_af_timing]`。`afs_` 统计 AF-S，`afc_` 统计连续对焦，包含视频 AF-F。`model_avg_us` 是单次遮挡判断的平均耗时，`extra_avg_us` 是原厂选点后扩展处理的平均耗时。两者在不同任务中执行，单位为微秒。计数从开机累计，关闭不会清零。

## English

Starting with v0.39.0, choose **Photo shooting menu → Subject AF occlusion guard → ON** or **OFF**. The default is **OFF**. Existing saved choices are preserved. The guard requires host `1.70-r5.1` or `1.70-r5`. Its setting is stored in `EXTENSIONS/AFSHIELD.CFG` on the card that loaded the main module and supports U1, U2 and U3.

Use **AF-S** or **AF-C** in photo mode with subject detection in **Wide-area AF** (including C1 and C2) or **Auto-area AF**. Supported subjects include people, animals, birds, aircraft, vehicles and USB detections. Plain AF areas and manually initiated subject tracking do not use the guard.

Starting with v0.47.0, the Movie Shooting Menu offers the same setting for movie AF-S, AF-C and AF-F. The guard leaves phase-sample selection to the camera while a half-press locks AF-F.

- **ON** checks several phase-detection samples within the subject when a foreground object such as a branch or railing crosses the box. The guard keeps the selected subject and eye preference. It uses image detail and recent reliable readings to decide whether another sample in the current frame is more reliable. AF-C also checks consecutive frames during brief obstructions.
- **OFF** skips occlusion analysis and leaves phase selection to the camera. Subject detection, eye selection and live bird-head checks in wide-area AF-C remain active.

Very small or fully obscured subjects may offer no reliable alternative sample. Zoom in to check sharpness even if the box turns green or playback shows a small focus box. Reacquisition after occlusion has its own setting.

For timing, choose **Setup menu → Export log** and find `[subject_af_timing]`. The `afs_` prefix identifies AF-S. Counters under `afc_` cover continuous AF, including movie AF-F. The `model_avg_us` and `extra_avg_us` fields report average occlusion analysis and additional phase selection times in microseconds. They run in separate tasks. Counters accumulate from startup and persist when you turn the guard off.

## 版本更新 / Version history

### v0.47.0

- 合入 ADTouGou 的 [PR #76](https://github.com/JKWTCN/z7ii-extensions/pull/76)。线状遮挡判定会核对候选线的两端和相邻扫描线。发生缓慢遮挡时，即使离焦值没有突变，也可用两张不同的识别帧提供连续证据。同一帧重复读到只计一次。实际改选还取决于主体内部备选测距格的读数是否一致。
- 修复部分原厂人物和动物识别作业漏过灰度帧采集的问题。Z 7 II 照片 AF-C 人物模式已实机验证识别反馈能送达测距线程。
- [PR #76](https://github.com/JKWTCN/z7ii-extensions/pull/76) by ADTouGou checks both ends of a possible obstruction and confirms it against an adjacent scan line. For slow obstructions without a sudden defocus change, the guard can use evidence from two distinct recognition frames. A phase-sample change also requires agreeing alternatives inside the subject.
- Fixed grayscale frame capture for factory People and Animals recognition jobs that bypassed the previous hook. Delivery of recognition feedback to the AF worker was verified on a Z 7 II in photo AF-C with People detection.

### v0.39.0

- 照片拍摄菜单新增「主体识别 AF 防遮挡」，默认关闭。在 `1.70-r5` 上开启后，AF-S 和 AF-C 会核对主体内的测距点，减少前景遮挡物对对焦的干扰。
- Added Subject AF occlusion guard to the Photo Shooting Menu, off by default. When enabled on host `1.70-r5`, AF-S and AF-C compare phase samples within the subject to reduce interference from foreground objects.
