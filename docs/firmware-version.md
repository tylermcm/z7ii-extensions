# 自定义固件版本 / Custom firmware version

在 Nikon Z 7II 的「设定菜单 → 自定义固件版本」查看模块版本和已安装的宿主固件版本。模块版本显示在第一行。使用 `1.70-r4` 或 `1.70-r5` 时，下一行的 `BIN: SD` 或 `BIN: CFB` 表示本次实际加载模块的卡。从 v0.33.2 起，这张卡的[配置目录](quick-start.md#配置目录)在 FAT32 上为 `Z72EXT/`，在 exFAT 上为 `EXTENSIONS/`。

Open **Setup Menu → Custom firmware version** on the Nikon Z 7II to see the module version and installed host firmware revision. On `1.70-r4` or `1.70-r5`, `BIN: SD` or `BIN: CFB` on the second line identifies the module card. Starting with v0.33.2, the [settings folder](quick-start.md#settings-folder) on that card is `Z72EXT/` for FAT32 and `EXTENSIONS/` for exFAT.

![相机显示 SD 模块版本和宿主固件版本 / Camera menu showing the SD module version and host firmware revision](images/host-firmware-version.jpg)

## 导出日志 / Export log

在设定菜单「自定义固件版本」下方选择「导出日志」。右侧显示保存结果。每次成功导出会在同一配置目录中新建一份 `Z72DGnnn.LOG`，其中包括版本、启动计时、对焦框和录像等诊断信息。

In the Setup Menu, select **Export log** below **Custom firmware version**. The result appears on the right. Each successful export creates a new `Z72DGnnn.LOG` in the same settings folder on the module card with version, startup timing, focus-area box diagnostics, and movie diagnostics.

从 v0.39.0 起，导出时还会检查两颗 EXPEED 6 已保存的异常记录。若相机无响应，请在重新开机后尽早导出。主侧支持 1.70-r4 和 1.70-r5。副侧需要 1.70-r5，并从同一卡加载本版配对的 `Z72APP.BIN` 和 `Z72SLV.BIN`。副模块在启动时读取记录。

Starting with v0.39.0, **Export log** also checks for saved crash reports from both EXPEED 6 processors. If the camera freezes, export as soon as you can after restarting. The main processor supports hosts 1.70-r4 and 1.70-r5. The second processor reads its report at startup and requires 1.70-r5 with matching `Z72APP.BIN` and `Z72SLV.BIN` files from this release on the same card.

查看 `Z72DGnnn.LOG` 末尾的 `[exception]`。Check the `[exception]` section at the end of `Z72DGnnn.LOG`.

| 字段 / Field | 同编号附件 / Matching file |
| --- | --- |
| `master` | `EXMASnnn.LOG` |
| `slave` | `EXSLAnnn.LOG` |

| 状态 / Status | 含义 | Meaning |
| --- | --- | --- |
| `present` | 已保存同编号附件 | A matching report was exported |
| `none` | 未检测到异常记录 | No report detected |
| `incomplete` | 记录不完整，跳过该附件 | Incomplete report skipped |
| `unavailable` | 无法读取副侧快照，请检查宿主及配对模块 | Second processor snapshot unavailable. Check the host and module pair |

导出不会清除记录。部分故障来不及保存，新记录也可能覆盖旧记录。请核对附件中的 UTC 时间，保留同编号文件。日志可能包含设备信息和内存内容，公开分享前请检查。

Exporting leaves saved reports intact. Some failures leave no report, and a later crash can overwrite an earlier one. Check the UTC timestamp in each report and keep files with the same number together. Review logs for device information and memory contents before sharing them publicly.

从 v0.33.1 起，`[wide_af_bitmap]` 记录[自定义宽区域 AF](custom-wide-area-af.md) 的取景框绘制情况。C1 和 C2 共用本次开机的峰值和计数。若出现彩线，请在关机前导出日志。

Starting with v0.33.1, `[wide_af_bitmap]` reports how [custom wide-area AF](custom-wide-area-af.md#english) boxes are drawn. The peaks and counts cover both C1 and C2 since power-on. If colored lines appear, export the log before turning the camera off.

| 字段 / Field | 含义 | Meaning |
| --- | --- | --- |
| `bitmap_hook` | 0 等待安装，1 已就绪，2 安装条件不匹配 | 0 pending, 1 ready, 2 installation mismatch |
| `lcd_peak_bytes`、`evf_peak_bytes` | 后屏和电子取景器各自的放大框位图峰值，单位为字节 | Largest enlarged bitmap in bytes for the monitor and viewfinder, respectively |
| `large_draws` | 位图超过单槽容量的绘制次数 | Draws that needed more than one buffer slot |
| `bank_switches` | 模块额外触发的缓冲换组次数 | Extra buffer bank switches requested by the module |
| `fallbacks` | 可用容量不足时改用原厂框尺寸的次数 | Draws that reverted to the stock box size because the enlarged bitmap did not fit |

`[movie_slow_shutter]` 记录慢门录像和封尾状态。按实际写入量判断容量时，`storage_budget_mib` 和 `storage_used_mib` 分别记录容量预算和已用量，单位为 MiB。The `[movie_slow_shutter]` section reports slow-shutter recording and finalization status. When byte-based capacity checks are active, `storage_budget_mib` and `storage_used_mib` report the byte budget and usage in MiB. [视频慢门 / Movie slow shutter](movie-slow-shutter.md)

从 v0.33.2 起，`[movie_slow_shutter]` 中的 `clip_number` 用于区分本次开机后的不同录制。排查 4K 片头异常时，请在每段停录后、下一段开录前导出日志，并保留对应的原始视频。`carried` 记录是否沿用了取景慢门，`first_period_us` 是首张画面输入时测得的传感器周期（微秒），`start_repeats` 是首次曝光额外编码的样本数。

Starting with v0.33.2, `clip_number` in `[movie_slow_shutter]` distinguishes takes since power-on. For 4K startup issues, export a log after each take and before starting the next one. Keep the matching original video. `carried` reports whether recording kept the live-view slow shutter speed. `first_period_us` gives the sensor period in microseconds at the first video input. `start_repeats` counts extra encoded samples of the first exposure.

从 v0.33.0 起，慢门日志也记录设置读取与保存、时序重试和慢门退出原因。慢门异常时，请停录后在关机前导出。如果相机已经重启，导出的日志会记录本次开机的设置恢复状态。

Starting with v0.33.0, the slow-shutter section also reports settings load and save results, timing retries, and why slow shutter disengaged. If slow shutter behaves unexpectedly, export the log after recording and before turning the camera off. After a restart, the log reports settings restoration for the current session.

`[video_bitrate]` 记录当前档位、Hook 状态，以及最近一次原厂录像初始化使用的码率目标。The `[video_bitrate]` section reports the current setting, hook status, and targets from the most recent stock recording setup. [提升视频码率 / Increase video bitrate](movie-bitrate.md)

`[flexible_color]` 记录配方数量、已选 B 槽编号，以及选择器和 f2 拨盘的接入状态。The `[flexible_color]` section reports the preset count, selected B slot, and selector and f2 dial hook status. [风味灵活颜色 / Flexible Color](flexible-color.md)

`[shoulder_countdown]` 的 `state` 记录肩屏长曝光倒计时是否成功启用。`active` 表示曝光回调已安装。 [肩屏长曝光倒计时](shoulder-countdown.md)

The `state` field in `[shoulder_countdown]` reports whether the exposure countdown initialized. `active` means the exposure callbacks are installed. [Control-panel exposure countdown](shoulder-countdown.md#english)

## 版本更新 / Version history

### v0.39.0

- 「导出日志」可导出双 EXPEED 6 已保存的异常记录。副 E6 的记录需要 `1.70-r5` 宿主和本版配对的主、副模块。
- **Export log** can export saved crash reports from both EXPEED 6 processors. Reports from the second processor require host `1.70-r5` and the matching main and secondary modules from this release.

### v0.33.2

- 修复 FAT32 卡无法导出日志的问题，日志改存到 `Z72EXT/`。视频慢门日志增加 `clip_number`，用于区分同次开机后的不同录制。
- Fixed log export on FAT32 cards by saving logs to `Z72EXT/`. Added `clip_number` to slow-shutter diagnostics to distinguish clips recorded during the same power-on session.

### v0.33.1

- 导出日志新增 `[wide_af_bitmap]`，记录 C1/C2 区域框的位图峰值和绘制计数。
- Added `[wide_af_bitmap]` to exported logs, with peak bitmap sizes and draw counters for C1/C2 focus-area boxes.

### v0.33.0

- 视频慢门日志增加设置读写结果、时序重试和慢门退出原因。
- Added settings load and save results, timing retries, and the reason slow shutter disengaged to the slow-shutter diagnostics.

### v0.32.0

- 识别 `1.70-r5` 双 E6 宿主并显示模块加载卡。
- Identifies the `1.70-r5` dual EXPEED 6 host and shows which card supplied the module.

### v0.30.0

- 设定菜单新增「导出日志」，将含有启动和录像诊断的编号日志保存到模块加载卡。
- Added **Export log** to the Setup Menu to save numbered startup and movie diagnostics to the module card.

### v0.28.0

- 识别发布的 `1.70-r4` 宿主并显示模块加载卡。
- Identifies the released `1.70-r4` host and shows which card supplied the module.

### v0.1.0-preview.35

- 新增宿主固件版本显示，可识别 `1.70-r1`、`1.70-r2` 和 `1.70-r3`。同期发布的宿主 `1.70-r3` 修复了首次启动时等待读卡灯熄灭后开机可能出现的取景异常。
- Added the installed host firmware revision with support for `1.70-r1`, `1.70-r2`, and `1.70-r3`. The separately released `1.70-r3` host fixed a first-boot live-view issue that could occur after waiting for the card-access lamp to turn off.

### v0.1.0-preview.26

- 首次在设定菜单加入「自定义固件版本」，显示 SD 模块版本、项目名称和目标固件。
- Added Custom firmware version to the Setup Menu, showing the SD module version, project name, and target firmware.
