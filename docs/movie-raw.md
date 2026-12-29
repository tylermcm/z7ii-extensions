# RAW 视频录制 / RAW video recording

简体中文 | [English](#english) · [录制与导出 / Recording and export](#录制与导出--recording-and-export)

RAW 视频和 [1080P25P N-Log 内录](movie-nlog.md)不能同时开启。切换前请先停录，关闭「N-Log 视频录制」。

在视频拍摄菜单的「视频文件类型」下一项打开「RAW 视频录制」。可单录 ZRV，也可同时保存普通视频。文件写入存储卡的原厂视频目录，双录文件使用相同的文件名。选择分段时，首段为 `.ZRV`，续段为 `.Z00`、`.Z01` 等。

| 机身选择 | RAW12 像素尺寸 | 支持帧率 |
| --- | --- | --- |
| FX 4K UHD | 3826 × 2158 | 23.976、25、29.97p |
| FX 1080p | 2070 × 1166 | 23.976、25、29.97、50、59.94p |

RAW 视频默认关闭。默认写 CFexpress／XQD，同时录制普通视频，普通视频目标跟随原厂设置。分段默认「不分段」，也可选 4、8、16、32 GiB。超时默认复制上一帧，可切换为黑帧或停止录制。4K 和 1080p 的无损压缩均默认「全部」。选择「关闭」可保存未压缩的打包 RAW12。CFexpress 的实际持续速度和场景决定实拍帧的比例。

开启麦克风后，单录和双录的 ZRV 都可保存 48 kHz 双声道 PCM，机身的「视频文件类型」可选 MOV 或 MP4。ZRV 含有 PCM 样本时，转换器会在 DNG 序列目录生成同名 WAV。

RAW 菜单选项保存在加载卡的 `EXTENSIONS/RAWDEV.CFG`，首次使用采用默认值。在 1080/100p、120p 等不支持 RAW 的规格下，RAW 保持未就绪，机身沿用原厂录像流程。切换到这些规格时，模块解除 RAW 待机和中断钩子。 若支持档位的实际录制源未通过校验，可在 RAW 目标卡根目录查看 `Z72FPnnn.LOG`。

## 录制与导出 / Recording and export

```mermaid
flowchart TD
    record["机内 RAW 录制<br/>RAW recording"] --> zrv[".ZRV + .Z00, .Z01, …<br/>分段时有续段 / Extra files when split"]
    record -->|双录 / Record both| video["同名 MOV 或 MP4<br/>Matching MOV or MP4"]
    zrv -->|打开首段 / Open first segment| convert["ZRV-CinemaDNG"]
    video -.->|可选同步 / Optional sync| convert
    convert --> dng["CinemaDNG 序列 / CinemaDNG sequence"]
    convert -->|含 PCM / PCM present| wav["同名 WAV / Matching WAV"]
```

导出整段录像时，将续段与首段放在同一目录，再把 `.ZRV` 首段拖入转换器。找到并校验同期同名 MOV 或 MP4 后，默认开启「同步到 MOV」，按机内记录的帧对应表对齐。片头缺少 RAW 的区间补黑，RAW 超时帧按所选方式补齐。可分别导出超时帧和同步帧报表。[下载 Windows 转换器](../releases/ZRV-CinemaDNG.exe)

## English

RAW video and [internal N-Log](movie-nlog.md#english) are mutually exclusive. Stop recording and turn off **N-Log recording** before switching to RAW.

Open **RAW video recording** below **Video file type** in the video shooting menu. Record ZRV alone or alongside normal video. Files use the Nikon video folder, and paired recordings share a basename. When splitting is enabled, `.ZRV` is followed by `.Z00`, `.Z01`, and so on.

FX UHD records 3826 × 2158 RAW12 at 23.976, 25, or 29.97p. FX 1080p records 2070 × 1166 RAW12 at 23.976, 25, 29.97, 50, or 59.94p. Lossless compression defaults to All frames for both UHD and 1080p. Select Off to record uncompressed packed RAW12. RAW is off by default. Options are saved in `EXTENSIONS/RAWDEV.CFG` on the module card. For formats outside the RAW support list, including 1080/100p and 120p, the camera uses its normal recording path. Switching to one of these formats disarms RAW standby and removes its interrupt hook. If the recording source fails validation in a supported format, check for `Z72FPnnn.LOG` on the selected RAW card.

With the microphone enabled, ZRV can record 48 kHz stereo PCM in both recording modes, with the camera's **Movie file type** set to either MOV or MP4. If the ZRV contains PCM samples, the converter saves a matching WAV alongside the DNG sequence.

Keep the segments in the same folder and open the `.ZRV` first segment in the converter to combine them. When the matching MOV or MP4 passes validation, sync is enabled by default. The converter uses the camera's frame map, fills the leading gap with black, and applies the selected replacement to timed-out RAW frames. ZRV can store the starting camera orientation. [Recording and export flowchart](#录制与导出--recording-and-export) · [Windows converter](../releases/ZRV-CinemaDNG.exe)

从 v0.35.0 起，RAW 内录开关和子菜单选项可随 U1、U2 和 U3 保存和恢复。切档时如仍在录制或关档，新设置会在录制管线空闲后生效。 [U 档扩展设置](user-settings.md)

Starting with v0.35.0, the RAW video switch and its submenu options can follow U1, U2, and U3. If recording or file finalization is still in progress, the new settings take effect when the recording pipeline is idle. [U-mode extension settings](user-settings.md#english)

## 取景图标 / Live view icon

自 v0.35.0 起，启用「RAW 视频录制」后，视频取景画面会显示白色 `RAW` 图标。首帧成功写入后，图标自动变红。停录后恢复白色，关闭 RAW 录制后隐藏。单录 ZRV 和同时录制普通视频时均适用。

Starting with v0.35.0, enabling RAW video recording shows a white `RAW` icon in movie live view. The icon turns red automatically after the first RAW frame is written, returns to white when recording stops, and disappears when RAW video recording is turned off. It works for ZRV-only and simultaneous standard video recording.

[v0.36.0 图标修复 / v0.36.0 icon fix](#v0360)

Nikon Z 7II 实机照片 / On-camera photos from a Nikon Z 7II · FX 1080p 25p

| 待机 / Standby | 录制中 / Recording |
| --- | --- |
| ![视频待机，右侧显示白色 RAW 图标 / White RAW icon during movie standby](images/z7ii-raw-icon-standby.jpg) | ![正在录制，右侧显示红色 RAW 图标 / Red RAW icon during recording](images/z7ii-raw-icon-recording.jpg) |

## 实拍对比 / Frame comparisons

下方两组横拍对比均先在转换器中启用「同步到 MOV」，再从 CinemaDNG 序列与原厂 MOV 取同一帧号。左侧 CinemaDNG 经去马赛克和独立白平衡渲染。两侧按共同取景范围对齐，分别显示为 960 × 540。

Each landscape pair uses the same frame number from the MOV-synced CinemaDNG sequence and the Nikon MOV. The CinemaDNG still on the left is rendered with demosaicing and independent white balance. Both panels show the shared field of view at 960 × 540.

### FX 1080p 59.94p

`DSC_9650` · ZRV 源第 284 帧 · CinemaDNG 和 MOV 均为同步后的第 421 帧（7.01 秒）

![1080p 59.94p 对比，左为 ZRV RAW，右为同期 MOV / ZRV RAW on the left, matching MOV on the right](images/z7ii-zrv-mov-hd-5994.jpg)

### FX 4K 29.97p

`DSC_9647` · ZRV 源第 457 帧 · CinemaDNG 和 MOV 均为同步后的第 536 帧（17.85 秒）

![4K 29.97p 对比，左为 ZRV RAW，右为同期 MOV / ZRV RAW on the left, matching MOV on the right](images/z7ii-zrv-mov-uhd-2997.jpg)

`DSC_9647` 第 791 帧的播放器截图对比 / Playback comparison at frame 791.

**同步导出的 CinemaDNG / MOV-synced CinemaDNG**

![DSC_9647 的 CinemaDNG 播放截图 / CinemaDNG playback](images/z7ii-dsc-9647-cinemadng-playback.png)

**原厂 MOV / Nikon MOV**

![DSC_9647 的原厂 MOV 播放截图 / Nikon MOV playback](images/z7ii-dsc-9647-mov-playback.png)

### 4K 30p 竖拍 ZRV / 4K 30p portrait ZRV

`DSC_9654`（29.97p）。左侧为 ZRV 导出的 CinemaDNG，右侧为原厂 MOV。转换器将开录方向写入每张 DNG 的 `Orientation` 标签，支持该标签的播放器会自动按竖拍方向显示。

`DSC_9654` (29.97p). The left pane shows CinemaDNG exported from ZRV, and the right pane shows the Nikon MOV. The converter writes the starting camera orientation to each DNG's `Orientation` tag so compatible players display it upright automatically.

![4K 30p 竖拍对比，左为带自动旋转方向元数据的 CinemaDNG，右为原厂 MOV / Portrait CinemaDNG and Nikon MOV](images/z7ii-zrv-mov-uhd-30p-portrait.png)

### 转换器同步结果 / Converter sync results

`DSC_9650` · 1080p 59.94p · 1872 帧 / 31.23 s

![1080p 59.94p 双录的同步预览](images/z7ii-zrv-mov-sync.png)

`DSC_9647` · 4K 29.97p · 2736 帧 / 91.29 s

![4K 29.97p 双录的同步完成截图，输出与 MOV 同为 2736 帧 / Completed MOV sync with 2,736 frames](images/z7ii-zrv-mov-sync-uhd.png)

## 版本更新 / Version history

### v0.39.0

- 修复了在 1080/100p、120p 等不支持 RAW 录制的规格下仍挂接 RAW 中断的问题。
- Fixed an issue where RAW interrupt hooks remained active in unsupported formats such as 1080/100p and 120p.

### v0.37.0

- 修复启用 RAW 视频录制后，照片模式开机拍照可能卡死的问题。修复拍照后切回录像模式时漏录 ZRV 的问题。已通过 Z 7 II 实机验证。
- Fixed a possible freeze when taking a photo after powering on in photo mode with RAW video recording enabled. Fixed missing ZRV files after taking a photo and returning to movie mode. Verified on a Z 7 II.

### v0.36.0

- 修复视频取景中切换 P、A、M 曝光模式后重新对焦时，RAW 图标偶尔显示不完整的问题。
- Fixed an issue where refocusing after switching between P, A, and M exposure modes could partially erase the RAW icon in movie live view.

### v0.35.0

- 新增 RAW 内录取景图标。启用时显示白色，首帧写入后变红，停录后恢复白色。 [实机照片](#取景图标--live-view-icon)
- Added the RAW recording icon in movie live view. It is white when enabled, turns red when the first frame is written, and returns to white when recording stops. [On-camera photos](#取景图标--live-view-icon)
- 修复照片回放中从闪光拍摄数据页切到优化校准数据页时卡死的问题。
- Fixed a freeze when switching from Flash Data to Picture Control Data during photo playback.
- RAW 内录开关和子菜单选项支持随 U1、U2、U3 保存和恢复。 [U 档扩展设置](user-settings.md#v0350)
- The RAW recording switch and submenu options can follow U1, U2, and U3. [U-mode extension settings](user-settings.md#v0350)

### v0.26.1

- 修复机身「视频文件类型」设为 MP4 时，单录 ZRV 缺少 PCM、转出 CinemaDNG 时不生成 WAV 的问题。
- Fixed missing PCM in ZRV-only recordings when the camera's Movie file type is set to MP4. CinemaDNG export can now generate the companion WAV.

### v0.1.0-preview.52

- FX 1080p 的 RAW 视频接入原厂 NEF 硬件无损压缩。「全部」逐帧编码，「混合」在编码器忙或输出超限时可回退到打包 RAW12。
- 配套的 CinemaDNG 转换器 v1.27.13 支持 1080p NEF 帧，并在「导出详细帧表」中显示逐帧编码和编码耗时。
- Added Nikon NEF hardware lossless compression for FX 1080p RAW video. All frames uses NEF for every captured frame. Mixed can fall back to packed RAW12 when the encoder is busy or the output exceeds its limit.
- CinemaDNG converter v1.27.13 supports 1080p NEF frames. The detailed frame report includes the codec and encoding time for each frame.

### v0.1.0-preview.51

- 修复 RAW 视频录制菜单中的 ON／OFF 和 SD／C/X 状态显示，补齐「混合」和「跟随原厂设置」中的缺字。
- Fixed ON/OFF and SD/C/X indicators in the RAW video menu and supplied the missing glyphs in the Chinese labels for Mixed and Use camera setting.

### v0.1.0-preview.49

- 新增 RAW 视频录制，录制选项统一保存到 `Z72APP.CFG`。ZRV 记录开录时的相机方向，续段沿用该方向。转换为 CinemaDNG 时，每帧 DNG 都会写入方向元数据。
- Added RAW video recording, with recording options saved in `Z72APP.CFG`. ZRV records the camera orientation at the start of each clip and carries it across segments. CinemaDNG export writes that orientation to every DNG frame.
