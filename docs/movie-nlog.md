# 1080P25P N-Log 内录

[简体中文](#简体中文) · [English](#english)

## 简体中文

从 v0.47.0 起，Nikon Z 7II 可以不接 HDMI 录机，直接将 N-Log 视频录到存储卡。输出固定为 **1920 × 1080、25p、12 位 YUV 4:2:2**，使用无损压缩的 `.NLC` 格式。用 [ztools](https://github.com/JKWTCN/ztools) 在电脑上转换为 MKV。

### 开始录制

1. 进入视频模式，断开 HDMI，关闭 [RAW 视频录制](movie-raw.md) 和 [Open Gate](movie-open-gate.md)。选择 FX、1920 × 1080 25p，关闭电子减震。需要声音时，将原厂麦克风灵敏度设为自动或手动，检查电平表。
2. 打开 **视频拍摄菜单 → 1080P25P N-Log 内录 → N-Log 视频录制**，选择 **ON**，按 OK 保存。开关默认关闭。即使选择 FX 4K 25p 取景，写出的 NLC 仍为 1080p 25p。
3. 退出菜单，等白色 **LOG** 图标出现。按一次实体 **REC** 开始录制。首帧完整写入后，图标变红，右上角从 `00:00` 开始显示已录片长。若打开机身的「红色REC画面指示器」，取景画面也会显示原厂红框。
4. 再按一次 **REC** 停录。等取景图标恢复白色且写卡灯熄灭，再关机或取卡。要恢复普通 MOV／MP4 录制，请将「N-Log 视频录制」设为 **OFF**。

| 机身菜单入口 | 录制与分段选项 |
| --- | --- |
| ![视频拍摄菜单中选中 1080P25P N-Log 内录](images/movie-nlog/menu.png) | ![N-Log 视频录制为 ON，文件分段为 OFF](images/movie-nlog/options.png) |

琥珀色 **LOG** 表示正在准备、收尾或录制异常。如果一直没有变红，先检查视频规格、HDMI 连接和存储卡。录制及收尾期间机身保持唤醒，完成后按原厂待机时间休眠。N-Log 自带正计时，独立于普通视频的[录制正计时开关](movie-record-countup.md)。

### 存储卡和分段

- 录像保存到录像卡的 `NLOG/` 目录，首次使用时自动创建。按原厂主插槽优先选择可用卡，文件名为 `Z72NL000.NLC`、`Z72NL001.NLC` 等。设置保存在加载模块的卡上，exFAT 使用 `EXTENSIONS/NLOG.CFG`，FAT32 使用 `Z72EXT/NLOG.CFG`。
- **文件分段 (GiB)** 默认不分段，菜单右侧显示 **OFF**。也可选 **4、8、16、32 GiB**。从 v0.48.0 起，选择 **32 GiB** 后，返回上一级菜单可在「文件分段 (GiB)」右侧看到 **32**。模块在达到上限前另开文件，保持每帧完整，计时跨段累计。FAT32 卡请选择 **4 GiB**。更大的单文件需要 exFAT。
- 建议使用持续写入速度足够的 CFexpress 卡。实机样片共 1,488 帧，片长 59.52 秒，约 5.13 GB，平均写入约 86 MB/s。画面内容和噪声会影响文件大小，写卡持续跟不上时录制可能提前停止。

### 用 ztools 转换 NLC

1. 把素材复制到电脑，打开支持 NLC 的 [ztools](https://github.com/JKWTCN/ztools)，选择 **N-Log 内录**，拖入一个 `.NLC` 文件。
2. 检查片长、帧数和音轨。查看信息无需 FFmpeg。导出时需要本机安装 FFmpeg，Windows 也可把 `ffmpeg.exe` 放在 `ztools.exe` 旁。已安装 Homebrew 的 Mac 可运行 `brew install ffmpeg`。安装后重新选择片段。
3. 选择 **导出无损 MKV**，为每个分段分别指定新的输出文件名。导出使用 FFV1，保留 12 位 4:2:2 画面，不自动套用 LUT。录到的音频为 48 kHz、16 位双声道 PCM。

![ztools 正在导出 1,488 帧的 NLC 样片，界面显示片长和音频缺口](images/movie-nlog/ztools.png)

截图中样片的最后 0.336 秒没有录到音频。ztools 会用静音补齐缺口，保持音轨位置。完全没有音轨的片段仅导出画面。

## English

**1080P25P Internal N-Log** records losslessly compressed `.NLC` files to a card in the Nikon Z 7II without an HDMI recorder. Output is fixed at **1920 × 1080, 25p, 12-bit YUV 4:2:2**, including when the camera uses FX 4K 25p live view.

### Record a clip

1. Disconnect HDMI and turn off [RAW video recording](movie-raw.md#english) and [Open Gate](movie-open-gate.md#english). Select FX, 1920 × 1080 at 25p and turn electronic VR off. For sound, use automatic or manual microphone sensitivity and check the level meters.
2. Select **Movie Shooting Menu → 1080P25P Internal N-Log → N-Log recording → ON** and press OK. The default is OFF. See the [camera screenshots](#开始录制).
3. Wait for the white **LOG** icon and press **REC**. The icon turns red after the first complete frame reaches the card. The elapsed time starts at `00:00` independently of the [standard recording timer](movie-record-countup.md#english). The camera displays its red REC frame if that option is enabled.
4. Press **REC** again to stop. The camera stays awake through the final writes. Wait for the white icon and for the card access lamp to go out before powering off or removing the card. Amber indicates preparation, finalization or an error. Turn **N-Log recording** off to resume normal MOV or MP4 recording.

### Files and conversion

The recorder prefers the primary slot and uses the other card if the primary is unavailable at startup. Files are numbered from `NLOG/Z72NL000.NLC`. Settings are stored on the module card in `EXTENSIONS/NLOG.CFG` on exFAT or `Z72EXT/NLOG.CFG` on FAT32.

**File splitting (GiB)** defaults to **OFF**. Choose 4, 8, 16 or 32 GiB to start a new file before reaching the limit. Starting with v0.48.0, selecting **32 GiB** shows **32** beside **File splitting (GiB)** when you return to the parent menu. The timer continues across files. Choose **4 GiB** for FAT32 or use exFAT for larger files. A 59.52-second camera sample occupied 5.13 GB, averaging about 86 MB/s. Data rate varies with the scene. Use a fast card with adequate sustained write speed.

Open **N-Log footage** in [ztools](https://github.com/JKWTCN/ztools), drop in one NLC segment and choose **Export lossless MKV**. Export each segment separately. Inspecting a clip requires no FFmpeg. For export, put FFmpeg on PATH or place `ffmpeg.exe` beside `ztools.exe` on Windows. On a Mac with Homebrew, run `brew install ffmpeg` and reselect the clip.

The MKV contains 12-bit 4:2:2 FFV1 video with no LUT applied and 48 kHz, 16-bit stereo PCM when available. The [example above](#用-ztools-转换-nlc) shows a 0.336-second audio gap. ztools fills gaps with silence and exports video alone when the source has no audio.
