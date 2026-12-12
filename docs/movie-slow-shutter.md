# 视频慢门

在 **视频拍摄菜单 → 视频慢门 (M)** 选择 **ON**。开关默认 **OFF**，保存在加载卡的 `EXTENSIONS/SLOWDEV.CFG`，重启后保留。

使用视频 **M 档、FX 画幅、机内普通录像**。用主指令拨盘从原厂下限继续向慢拨。取景会跟随所选曝光，录制中也可用主指令拨盘换档。开录和停录时，相机会切换采集模式，画面可能有短暂过渡。

| 画面尺寸 | 可用帧率      | 新增快门档位（秒）                                                           |
| -------- | ------------- | ---------------------------------------------------------------------------- |
| FX 1080p | 24p、25p      | 1/20、1/15、1/13、1/10、1/8、1/6、1/5、1/4、1/3、1/2.5、1/2、1/1.6、1/1.3、1 |
| FX 4K    | 24p、25p、30p | 1/4、1/3、1/2.5、1/2、1/1.6、1/1.3、1                                        |

1080p 通过补帧维持原厂输出帧率。FX 1080p 25p 的一秒慢门录制使用最近完成曝光的帧，以减少录像画面延迟。4K 开录时沿用取景慢门。第一张画面可能编码多次，共用一次曝光的显示时间。后续每次曝光编码一次。片头的动作节奏可能略慢，音频保留完整时长。开启 RAW 视频录制时，慢门暂停。启用扩展快门速度范围的 4K 录像最长 29 分 59 秒。

### 4K 录制时限

支持大文件的录像卡如果按原厂估算会在 29:59 前停录，模块在确认容量信息后按实际写入字节数判断容量停录，并预留封尾空间。需要分段的卡沿用原厂时限。屏幕显示原厂估算的剩余时间。4K 慢门每段仍以 29:59 为上限。

## English

Set **Movie shooting menu → Extended shutter speeds (mode M)** to **ON**. The switch defaults to **OFF** and is saved in `EXTENSIONS/SLOWDEV.CFG` on the module card.

Use **movie mode M**, **FX**, and ordinary in-camera recording. Turn the main command dial past the camera’s slowest stock shutter speed. Live view follows the selected exposure, and you can change shutter speed with the main command dial during recording. The camera may show a brief transition when it changes capture modes at the start or end of a recording.

| Frame size | Frame rates       | Additional shutter speeds                   |
| ---------- | ----------------- | ------------------------------------------- |
| FX 1080p   | 24p and 25p       | 14 steps from 1/20 s to 1 s                 |
| FX 4K      | 24p, 25p, and 30p | 1/4, 1/3, 1/2.5, 1/2, 1/1.6, 1/1.3, and 1 s |

1080p repeats frames to maintain the stock output frame rate. At one second in FX 1080p at 25p, recording uses the latest completed exposure to reduce image latency. In 4K, recording keeps the slow shutter speed selected in live view. The first exposure may be encoded several times within a single display interval. Each subsequent exposure is encoded once. Motion may look slightly slower at the start. Audio retains its full duration. Enabling RAW video pauses slow shutter. With Extended shutter speeds active, 4K clips have a maximum duration of 29 minutes and 59 seconds.

### 4K recording limits

If the stock estimate would end a clip before 29:59 on a card that supports large files, the module checks the available space and uses actual bytes written to decide when to stop for capacity. It reserves space to finalize the file. Cards that require files to be split follow the stock limit. The camera displays the stock estimate, and each 4K slow-shutter clip remains limited to 29:59.

## 版本更新 / Version history

### v0.33.2

- 修复 FX 4K 连续录制时，再次开录可能回到 1/30 秒或片头亮度突然变化的问题。缩短首张画面的停留时间，改善 MP4 视频与 AAC 音频的交错写入和时间戳兼容性。
- 在 `1.70-r5` 宿主上以 FX 4K 30p、1/4 秒、MP4／AAC 连续实拍两段。第二张画面分别在 0.375 秒和 0.325 秒出现。两段均未出现片头亮度跳变，音视频轨等长，FFmpeg 4.3.1 按默认设置同时解码两轨均无警告。
- Fixed a return to 1/30 s on subsequent FX 4K takes and a sudden change in brightness at the start. Reduced the first frame hold and improved audio/video interleaving and timestamp compatibility in MP4 files with AAC audio.
- In two consecutive tests on host `1.70-r5` at FX 4K 30p, 1/4 s and MP4/AAC, the picture first changed at 0.375 s and 0.325 s respectively. Neither clip showed a jump in brightness. Both had matching audio and video durations and decoded without warnings using FFmpeg 4.3.1 with default settings.

### v0.33.1

- 修复照片 f2 自定义控制接入后，进入实时取景再开启视频慢门时开关可能停留在 OFF 的问题。已在 Z 7II 实机确认可以开启、保存并在重启后恢复 ON。原有 f2 按键分配可以继续使用。
- Fixed an issue where the switch could stay OFF after entering live view with photo f2 Custom controls active. On-camera testing on a Z 7II confirmed that the switch turns on, saves the setting and restores it after a restart. Existing f2 assignments can be kept.

### v0.33.0

- 修复持续录制时短暂的传感器时序偏差可能导致慢门提前退出的问题。模块会尝试重新应用所选快门。「导出日志」记录慢门设置恢复、录制中的换档和重试，以及慢门退出原因。
- 修复 FX 4K 慢门 MP4 长录后视频轨可能被压短的问题。封尾时将录制时钟与 AAC 音轨之间的小幅偏差分摊到视频时间表中。在 1.70-r5 宿主上以 FX 4K 30p、1/4 秒实拍至 29:59 自动停录，6,773 帧全部写入，成片音视频轨均为 30 分 1.280 秒。
- Fixed a brief sensor timing mismatch that could cause slow shutter to disengage during recording. The module retries the selected shutter speed. **Export log** reports settings restoration, shutter changes and retries during recording, and the reason slow shutter disengaged.
- Fixed shortened video playback after a long FX 4K slow-shutter MP4 recording. Finalization distributes small differences between the recording clock and the AAC track across the video timeline. An on-camera test on host firmware 1.70-r5 at FX 4K 30p and 1/4 s stopped automatically at 29:59. The clip contained all 6,773 frames, and both tracks ran for 30 minutes 1.280 seconds.

### v0.32.0

- 修复了因录制中裁剪 AAC 批次而提前停录的问题。在 1.70-r5 宿主上，以 FX 4K 30p、MP4／AAC 和 1/4 秒实拍 10 分 23 秒，音画等长并完整解码。
- Fixed premature stops caused by AAC batch trimming during recording. An on-camera test on a 1.70-r5 host at FX 4K 30p, MP4/AAC, and 1/4 s recorded for 10 minutes 23 seconds. Both tracks had matching durations and decoded to the end.
