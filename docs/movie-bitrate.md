# 提升视频码率 / Increase video bitrate

## 简体中文

在 Nikon Z 7II 的「视频拍摄菜单」中选择「提升视频码率」，位于「视频品质」之后。选 ON 并按 OK 后，下一次录制会使用提升档。菜单右侧显示当前档位，默认 OFF。

下表为峰值／平均目标，单位 Mbps。目标码率用于编码器的码率控制，成片的平均码率会随画面变化。

| 原厂高画质规格 | OFF | ON |
|---|---:|---:|
| 4K 24p／25p／30p | 144／120 | 156／130 |
| 1080p 50p／60p | 56／48 | 72／60 |
| 1080p 24p／25p／30p | 28／24 | 48／40 |
| Open Gate 1372P 25p／30p | 28／24 | 48／40 |
| Open Gate 1372P 50p | 56／48 | 72／60 |

4K 50p／60p、1080p 100p／120p、标准画质和慢动作使用原有码率。组合模块把档位保存在实际加载 `Z72APP.BIN` 的卡上的 `EXTENSIONS/BITRATE.CFG`。首次从独立测试版换到组合模块时，在菜单中重新选择档位。

### 实机数据

2026-12-08，Z 7II C 1.70 和 1.70-r4 宿主，使用独立测试模块录制 MP4。以下为视频流的实测平均码率。

| 场景及规格 | OFF | ON | 实测变化 |
|---|---:|---:|---:|
| 1080p60，运动场景 | DSC_3315，50.11 Mbps | DSC_3314，62.45 Mbps | +24.6% |
| 4K25p | DSC_3245，120.14 Mbps | DSC_3246，131.44 Mbps | +9.4% |

1080p60 的 `Z72DG000.LOG` 与 `Z72DG001.LOG` 分别记录了 ON 的 72／60 Mbps 和 OFF 的 56／48 Mbps。运动场景的实测增幅为 24.6%，接近平均目标的 25% 增幅。此前静止场景的 ON 档样片 DSC_3313 也配置为 72／60 Mbps，实际平均为 37.27 Mbps。两段运动样片都是 1920×1080、59.94 fps、H.264 High Level 5.0，视频和音频均完整解码到片尾。4K25p 的两段均为 H.264 High Level 5.1，视频和音频也完整解码。

另一次 1080p30 短片按拍摄顺序将 DSC_3310 归为 OFF、DSC_3309 归为 ON，实测为 24.02 和 28.72 Mbps，相差 19.6%。这组档位依据拍摄顺序推定。其余规格的码率参数已离线核对，组合模块仍待实机验收。

停录后可以在「设定菜单」的「自定义固件版本」下方选择「导出日志」。`[video_bitrate]` 段记录 Hook 状态、当前档位和最近一次原厂录像初始化查到的目标码率。用 MP4 或 MOV 视频轨实测码率对照日志中的目标值。

### Open Gate

从 v0.39.2 起，**1372P 25、30、50** 的高画质录像共用此开关。`[video_bitrate]` 中的 `last_open_gate=1` 表示这次查表用于 Open Gate 录制。日志尺寸字段显示用于查表的 1920×1080 档位，成片为 2058×1372。 [Open Gate 与 50p 已知问题](movie-open-gate.md#50p-已知问题)

## English

Open **Movie Shooting Menu → Increase video bitrate**, right after **Movie quality**. Choose **ON** and press **OK** to use the higher targets for the next recording. The current setting appears on the right and defaults to **OFF**.

Rates below are peak / average targets in Mbps. The actual average varies with the footage.

| Stock high-quality mode | OFF | ON |
|---|---:|---:|
| 4K 24p / 25p / 30p | 144 / 120 | 156 / 130 |
| 1080p 50p / 60p | 56 / 48 | 72 / 60 |
| 1080p 24p / 25p / 30p | 28 / 24 | 48 / 40 |
| Open Gate 1372P 25p / 30p | 28 / 24 | 48 / 40 |
| Open Gate 1372P 50p | 56 / 48 | 72 / 60 |

4K 50p / 60p, 1080p 100p / 120p, normal quality, and slow motion use their existing rates. The combined module stores the setting in `EXTENSIONS/BITRATE.CFG` on the card that loaded `Z72APP.BIN`. Select the setting again when switching from the standalone trial.

### On-camera results

On December 8, 2026, a Z 7II on C 1.70 with the 1.70-r4 host recorded these MP4 clips using the standalone trial.

| Scene and mode | OFF, measured | ON, measured | Change |
|---|---:|---:|---:|
| 1080p60, motion | DSC_3315, 50.11 Mbps | DSC_3314, 62.45 Mbps | +24.6% |
| 4K25p | DSC_3245, 120.14 Mbps | DSC_3246, 131.44 Mbps | +9.4% |

The 1080p60 logs confirmed targets of 72 / 60 Mbps for ON and 56 / 48 Mbps for OFF. The measured increase of 24.6% was close to the 25% increase in the average target. With the same 72 / 60 Mbps targets, an earlier static shot, DSC_3313, averaged 37.27 Mbps. Both motion clips retained H.264 High Level 5.0, and both 4K25p clips retained High Level 5.1. All four decoded to the end with audio and video.

The earlier 1080p30 pair averaged 24.02 and 28.72 Mbps, a difference of 19.6%, with OFF and ON inferred from the recording order. The remaining modes were checked offline. The combined build is awaiting on-camera acceptance.

After recording, use **Setup Menu → Export log** below **Custom firmware version**. The `[video_bitrate]` section shows hook status, the current setting, and the target rates from the most recent stock recording setup.

### Open Gate

Starting with v0.39.2, the same switch applies to high-quality recording at **1372P 25, 30, and 50**. In `[video_bitrate]`, `last_open_gate=1` identifies an Open Gate recording setup. The logged dimensions refer to the 1920×1080 bitrate table entry. The recorded frame is 2058×1372. [Open Gate and the known 50p issue](movie-open-gate.md#50p-已知问题)

## 版本更新 / Version history

### v0.39.2

- 「提升视频码率」新增三个 1372P 高画质档位。
- **Increase video bitrate** now supports all three high-quality 1372P rates.

### v0.31.0

- 视频拍摄菜单新增「提升视频码率」，覆盖八个原厂高画质规格。用独立测试模块录制的 1080p60 运动样片，平均码率从 50.11 提升至 62.45 Mbps，增幅 24.6%。组合模块仍待实机验收。
- Added **Increase video bitrate** to the Movie Shooting Menu for eight stock high-quality modes. With the standalone trial, 1080p60 motion clips averaged 50.11 Mbps with OFF and 62.45 Mbps with ON, a 24.6% increase. On-camera acceptance of the combined module is pending.
