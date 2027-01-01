# C 连拍 / C-series bursts

## 中文

从 v0.49.0 起，Z 7II 可以拍摄 C30、C60 和 C120 高速 JPEG 连拍。**默认关闭**。如果想保留 3:2 构图，选 C30 或 C60。需要更密集地记录动作时，选 C120。

| 释放模式 | 标称速度 | 实测帧率 | 照片尺寸 | 比例 |
| --- | ---: | ---: | --- | --- |
| C30 | 30 张/秒 | 29.97 fps | 2058 × 1372 | 3:2，FX |
| C60 | 60 张/秒 | 59.94 fps | 2058 × 1372 | 3:2，FX |
| C120 | 120 张/秒 | 119.88 fps | 1920 × 1080 | 16:9 |

### 开启、拍摄和退出

1. 保持机身拨杆在照片位置。在**照片拍摄菜单 → C 连拍**选择 **ON**。若找不到这一项，请在[功能开关](feature-modules.md)中启用「释放模式」。同时保留「Open Gate」模块，视频规格菜单里无需另选 Open Gate。
2. 按释放模式键，在 H+ 和自拍之间选择 C30、C60 或 C120，按 OK 确认。也可以从照片 i 菜单或照片拍摄菜单的「释放模式」选择。开关只增加可选档位，选中 C 档后才会自动开启静音拍摄并切到视频取景。
3. 等取景稳定后，全按并按住快门，松开结束。先试一组短连拍，检查构图、曝光和可用空间。若长时间没有开始拍摄，约 30 秒后机身会退出准备状态，重新选择 C 档即可。
4. 等待保存完成再回放或切档。切回 S、CL、CH、H+ 或自拍会恢复进入 C 档前的静音设置。关闭「C 连拍」可移除三个 C 档。开关保存在加载模块的卡上，exFAT 使用 `EXTENSIONS/CSERIES.CFG`，FAT32 使用 `Z72EXT/CSERIES.CFG`。

| C30 | C60 | C120 |
| --- | --- | --- |
| [![释放模式选中 C30](images/c-series/c30.png)](images/c-series/c30.png) | [![释放模式选中 C60](images/c-series/c60.png)](images/c-series/c60.png) | [![释放模式选中 C120](images/c-series/c120.png)](images/c-series/c120.png) |

### 取景、卡灯和保存

- **取景会变成 16:9 视频取景。** 机身借用视频读出和处理通路，不生成视频文件。C30、C60 的成片上下会比取景画面多，请预留构图余量。机内回放登记的是表中的照片尺寸。
- **选中 C 档后，存储卡访问灯可能常亮。** 等待按快门时，C 连拍本身不读写存储卡。灯亮来自机身进入内部录像状态。按住快门时，JPEG 先暂存在内存中。
- **松开快门后才逐张写卡。** 此时有真实的卡写入。保存时间可能远长于拍摄时间，期间请勿关机、拔卡或取出电池。不要仅凭灯亮判断是否开始保存，也不要把保存中的亮灯当成待机。等保存完成、访问灯熄灭后再取卡。
- 每帧只存一份 JPEG，优先使用可写的主插槽，主插槽不可用时尝试另一槽。不要依赖双卡备份、RAW、RAW + JPEG、机身的照片尺寸或 JPEG 品质设置。压缩率会随单帧数据量和缓存预算调整。

### 曝光、对焦和时长限制

- **M 档**沿用照片快门、光圈、ISO 和自动 ISO 设置。A 档沿用光圈，P/S 档按视频程序曝光，非 M 档 ISO 由机身自动控制。帧率会限制最慢快门，超出视频可用范围的参数会调整。例如照片档的 1/50 秒无法在 C60 或 C120 中原样维持。建议光线充足时先用 M 档、1/250 秒或更快的快门试拍。
- 临时借用照片的对焦模式、AF 区域、主体识别、白平衡、测光和曝光补偿。视频通路不支持针点和动态区域，临时改用单点。点测光改用矩阵测光。对焦点位置由机身管理。结束后恢复原视频设置。
- 静音电子快门不支持闪光，快速运动可能变形，频闪光源下可能出现条纹。若静音原本关闭且正在使用仅闪光包围，请先结束包围。其他拍摄任务占用相机时不能开始 C 连拍。
- **10 秒是实测时长。** 实体快门不会在 10 秒自动停止。画面细节、噪点、可用缓存和卡的剩余空间都会影响可保存张数。缓存不足或帧处理跟不上时，当前连拍会提前结束。

### 实机验证

同一次开机按 C30 → C60 → C120 顺序连续三轮，每组按住至少 10 秒，组间等待保存完成。使用照片 M 档、1/250 秒、f/2.8、ISO 400、AF-C 单点。共保存 6292 张，逐张核对文件非空及机内登记尺寸，每组抽查首、中、末张的解码、时间和曝光。帧率为标称值的 1000/1001，实际张数随按下和松开的时刻略有变化。

| 轮次 | C30 | C60 | C120 |
| --- | ---: | ---: | ---: |
| 1 | 299 | 599 | 1198 |
| 2 | 299 | 599 | 1199 |
| 3 | 300 | 600 | 1199 |

## English

Available on the Z 7II from v0.49.0. **Off by default.** Choose C30 or C60 for 3:2 photos, or C120 for closer spacing between frames.

| Release mode | Measured rate | JPEG dimensions | Aspect ratio |
| --- | ---: | --- | --- |
| C30 | 29.97 fps | 2058 × 1372 | 3:2, FX |
| C60 | 59.94 fps | 2058 × 1372 | 3:2, FX |
| C120 | 119.88 fps | 1920 × 1080 | 16:9 |

### Using C modes

1. Leave the selector in photo mode. Set **Photo shooting menu → C-series bursts → ON**. Keep **Release mode** and **Open Gate** enabled in [Feature modules](feature-modules.md#english). You do not need to select an Open Gate movie format.
2. Press the release mode button and choose [C30](images/c-series/c30.png), [C60](images/c-series/c60.png) or [C120](images/c-series/c120.png) between H+ and the self-timer. Press OK. You can also use **Release mode** in the photo i menu or photo shooting menu. Selecting a C mode turns on silent photography and switches to movie live view.
3. Wait for live view to settle, then press the shutter all the way down and hold. Release to save. If standby times out after about 30 seconds, select the C mode again.
4. Wait for saving to finish. Selecting a regular release mode or the self-timer restores your previous silent photography setting. Turn **C-series bursts** off to remove the three choices. The switch is saved on the module card in `EXTENSIONS/CSERIES.CFG` on exFAT or `Z72EXT/CSERIES.CFG` on FAT32.

### Limitations

- **Live view switches to 16:9.** C30 and C60 photos include extra space above and below the preview. The camera uses the movie pipeline without saving a movie. Playback records the JPEG dimensions shown above.
- **The card access lamp may stay lit in C standby.** The internal recording state lights the lamp even though C standby performs no card reads or writes. While you hold the shutter, JPEGs accumulate in memory.
- **Actual card writes start after release.** Saving can take much longer than shooting. Do not power off or remove the card or battery during saving. Wait for saving to finish and the lamp to go out before removing the card.
- Each frame produces one JPEG on the primary card, falling back to the other slot if necessary. Dual-card backup, RAW, RAW + JPEG and the regular size and quality settings do not apply. Compression adapts to file size and available memory.
- M inherits shutter speed, aperture, ISO and Auto ISO. A inherits aperture. P and S use movie program exposure. ISO is automatic outside M. Movie limits apply, so C60 and C120 cannot maintain a photo shutter speed of 1/50 s. Try M and 1/250 s or faster in good light.
- C modes borrow photo focus mode, AF area, subject detection, white balance, metering and exposure compensation. Pinpoint and dynamic-area AF fall back to single-point AF. Spot metering falls back to matrix. The camera controls focus point position. The original movie settings return after capture.
- Flash is unavailable. Moving subjects may distort and flickering lights may cause banding. End flash-only bracketing before switching from non-silent shooting. Another capture operation can prevent C shooting from starting.
- The physical shutter has no automatic ten-second cutoff. Detail, noise, memory and free card space affect capacity. A full buffer or a missed frame can end a burst early.

In three consecutive rounds on a single boot, the Z 7II captured C30, C60 and C120 bursts of at least ten seconds each. All 6,292 files were present, nonempty and registered at the expected dimensions. The first, middle and last JPEGs of each burst decoded correctly. The test used M, 1/250 s, f/2.8, ISO 400 and single-point AF-C.
