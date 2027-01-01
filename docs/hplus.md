# H+ 提速 / H+ speed boost

[中文](#中文) · [English](#english)

## 中文

v0.49.0 可以分别为机械快门、电子前帘快门和电子快门开启 H+ 提速。已有的静音拍摄提速设置继续生效。新装时三个开关均为 OFF。

### 设置

1. 在**照片拍摄菜单 → H+ 提速**中打开需要的快门类型。若看不到入口，请检查设定菜单中的[功能开关](feature-modules.md)。
2. 将释放模式设为 **H+**。使用电子快门时开启**静音拍摄**。使用机械快门或电子前帘时关闭静音拍摄，再选择快门类型。选「自动」时，相机按每张照片实际使用的快门匹配开关。
3. 按住快门连拍，松开停止。将对应开关设为 OFF 可恢复原厂节奏。切换提速不会改变照片格式、曝光或对焦设置。

| 快门类型 | 首次使用或升级 | 加载卡上的配置文件 |
| --- | --- | --- |
| 机械快门 | 默认 OFF | `EXTENSIONS/HPLUSM.CFG` |
| 电子前帘快门 | 默认 OFF | `EXTENSIONS/HPLUSF.CFG` |
| 电子快门（静音拍摄） | 沿用 v0.48.0 的值，无配置时 OFF | `EXTENSIONS/HPLUS.CFG` |

使用短目录名时，配置目录为 `Z72EXT`。R2 和 R3 试用包的独立配置不会覆盖正式设置。

### 实测对比

Z 7II，FX，M 档，AF-C 单点，JPEG Fine。通过 USB 模拟快门按压，机身完成曝光、处理和写卡。表内速度单位为张/秒，按首末两次机内帧尾事件的时间差计算，包含起步阶段。每个数据点来自一组短连拍，括号内为张数。

**仅 JPEG，关闭与开启对比**

| 快门 | 曝光与 ISO | OFF | ON | 增幅 |
| --- | --- | ---: | ---: | ---: |
| 机械 | 1/50 秒，ISO 400 | 8.71（8） | 11.11（10） | 27.6% |
| 电子前帘 | 1/50 秒，ISO 400 | 8.69（8） | 10.63（10） | 22.3% |
| 静音电子 | 1/50 秒，ISO 400 | 7.10（10） | 10.46（16） | 47.3% |

机械与电子前帘采用 R2 实测数据，两条路径在 R3 中保持不变。静音电子采用 R3 对照轮数据。R2 对静音纯 JPEG 只调整请求间隔和双核分配。R3 在符合条件的 FX 12 位传感器读出路径上复用 RAW + JPEG 的时序优化，仍只保存 JPEG。

| 静音纯 JPEG | R2 | R3 | 相比 R2 |
| --- | ---: | ---: | ---: |
| 1/50 秒，ISO 400 | 7.33（11） | 10.46（16） | +42.7% |
| 1/1000 秒，ISO 6400 | 8.47（12） | 13.44（19） | +58.7% |

R3 在 1/50 秒、ISO 400、宽区域 AF（S）下另拍 21 张，平均 10.75 张/秒。整轮 89 张 JPEG 均完整解码，未发现坏片或漏写。其中使用 R3 路径的 56 张由主、副 EXPEED 6 各处理 28 张，组内逐张交替，未记录到 DMA 读出不完整或超时。1/1000 秒时 R2 和 R3 均有横向亮度波动，原因尚未确认。

**RAW + JPEG Fine，开启提速，1/50 秒、ISO 400**

| 快门 | 12 位 NEF | 14 位 NEF |
| --- | ---: | ---: |
| 机械 | 11.05（11） | 9.52（9） |
| 电子前帘 | 10.62（10） | 9.18（9） |

以上为 R2 实测。每对 NEF 和 JPEG 计一次曝光。R2 全部 12 组共 110 次曝光，110 个 JPEG 和 58 个 NEF 均完整解码。开启提速的 86 张中，主核处理 42 张，副核处理 44 张，各组内逐张交替。

作为历史参考，v0.48.0 的静音 RAW + JPEG Fine 使用机身快门实拍，条件为 1/50 秒、f/4、ISO 400、单点 AF-C。按照片时间戳计算，12 位从旧版的 7.06 提至 10.67 张/秒（44 张），14 位从 5.86 提至 8.87 张/秒（38 张）。这些数据使用不同的计时方式，未计入上表的增幅。

<a id="af-burst"></a>

### 开启主体识别后的 H+ 实测

Z 7II，FX、M 档、AF-C 自动区域、JPEG Fine。通过共享 USB 队列模拟按住快门 1.15 至 1.35 秒，按首末两次机内帧尾时间计算平均速度。除电子前帘为 1/50 秒、ISO 400 外，其余均为 1/1000 秒、ISO 6400。每种组合各测一组。表中「—」表示本轮未测。

| 快门与识别 | 提速 OFF（张/秒） | 提速 ON（张/秒） | ON 主核 / 副核张数 |
| --- | ---: | ---: | ---: |
| 静音，关闭识别 | — | 13.37 | 9 / 9 |
| 静音，增强人物 | 7.99 | 13.01 | 10 / 9 |
| 静音，原厂动物 | — | 13.02 | 8 / 8 |
| 静音，增强动物 Gen4 r6 | 8.00 | 13.02 | 8 / 8 |
| 机械，增强人物 | — | 13.64 | 8 / 8 |
| 电子前帘，增强人物 | — | 10.54 | 6 / 7 |

在相同的静音拍摄条件下，开启 H+ 提速后，增强人物和增强动物两组均提高了 5.02 张/秒，增幅约 63%。开启提速后，增强人物组比关闭识别组慢 0.36 张/秒，增强动物组慢 0.35 张/秒。

两组关闭提速的对照各出现一次副 E6 连续处理两张照片。开启提速后，扩展暂停了 57 次全幅人脸搜索和 20 次猫狗识别请求。167 次副核状态检查中有 3 次仍忙，相机保留原厂间隔。

8 组共 118 张，均能完整解码，未发现坏片或漏写。机内 DMA 完成数与成片数一致，未记录读出超时。提速的 98 张在各组内逐张交替，主、副 E6 各处理 49 张。场景中没有确认的人脸或猫狗目标，结果只反映识别任务运行时的短连拍表现，不能说明移动主体追踪或眼锁效果。

### 使用范围与排查

- 普通照片 H+ 支持 JPEG、RAW 和 RAW + JPEG。机械和电子前帘可使用 12 位或 14 位 NEF，不要求快于 1/320 秒，也可使用单点以外的 AF 区域。实际速度取决于曝光、对焦、主体识别、缓冲和写卡速度。短连拍结果不能预测满缓存后的速度。
- [PR #91](https://github.com/JKWTCN/z7ii-extensions/pull/91) 让静音 FX 在开启主体识别时也能使用提速读出时序。裁切画幅仍保留原厂读出时序。副 E6 上一项识别尚未完成时，先使用原厂间隔。
- 提速请求期间及最后一次请求后约 0.6 秒内，副 E6 优先处理照片。扩展的全幅人脸搜索和猫狗模型暂停，独立补眼、鸟类、飞机和车辆识别改用主 E6。自动识别选中的专用模型遵循相同规则。原厂识别继续工作，扩展识别框可能更新较慢或短暂消失。
- 闪光、包围曝光、多重曝光、间隔拍摄、延时摄影、焦距变化拍摄及由其他扩展接管的拍摄沿用原厂节奏。缓冲余量不足时会降速。检测到读出超时或已知全幅布局的 DMA 末地址异常时，本组后续照片停止提速。
- 如发现局部黑块、断层或取景未恢复，请停止连拍并保留原片。若菜单可用，在下一次按快门或关机前使用**设定菜单 → 导出日志**。`[hplus]` 中的 `first_64` 记录最多 64 张的实际分配，M 为主核，S 为副核。`min_request_ms` 是最短请求间隔，实际速度以时间戳为准。待写卡灯熄灭后再关机，重启后关闭对应开关。

## English

In v0.49.0 you can enable H+ speed boost separately for the mechanical shutter, electronic front-curtain shutter and electronic shutter. Upgrading preserves the previous silent photography setting. All three switches default to OFF on a new installation.

### Setup

1. Open **Photo shooting menu → H+ speed boost** and enable the shutter types you use. If the entry is missing, check [Feature modules](feature-modules.md#english).
2. Select **H+** release mode. Turn **Silent photography** on for the electronic shutter. For mechanical or electronic front-curtain operation, turn silent photography off and choose the shutter type. Auto follows the shutter the camera selects for each exposure.
3. Hold the shutter-release button to shoot a burst. Release it to stop. Switch the corresponding option off to restore stock timing. The switches leave image quality, exposure and focus settings unchanged.

| Shutter | Default or upgrade behavior | File on the module card |
| --- | --- | --- |
| Mechanical | OFF | `EXTENSIONS/HPLUSM.CFG` |
| Electronic front-curtain | OFF | `EXTENSIONS/HPLUSF.CFG` |
| Electronic (silent) | Keeps the v0.48.0 value, otherwise OFF | `EXTENSIONS/HPLUS.CFG` |

Cards using short directory names use `Z72EXT`. Separate settings from the R2 and R3 trials do not override these files.

### Measurements

The Z 7II used FX, manual exposure, single-point AF-C and JPEG Fine. USB simulated a shutter press. The camera exposed, processed and saved each image. Rates in fps include startup and use the elapsed time between the first and last internal sensor frame completions. Each result comes from one short burst. Numbers in parentheses are shot counts.

**JPEG only, boost off and on**

| Shutter | Exposure and ISO | OFF | ON | Gain |
| --- | --- | ---: | ---: | ---: |
| Mechanical | 1/50 s, ISO 400 | 8.71 (8) | 11.11 (10) | 27.6% |
| Electronic front-curtain | 1/50 s, ISO 400 | 8.69 (8) | 10.63 (10) | 22.3% |
| Electronic (silent) | 1/50 s, ISO 400 | 7.10 (10) | 10.46 (16) | 47.3% |

The mechanical and front-curtain results come from R2. R3 kept both paths unchanged. The silent results come from the R3 comparison. R2 changed the request interval and processor allocation for silent JPEG bursts. On eligible FX 12-bit sensor readouts, R3 also applies the timing optimization used for RAW + JPEG while saving only JPEG files.

| Silent JPEG only | R2 | R3 | Gain over R2 |
| --- | ---: | ---: | ---: |
| 1/50 s, ISO 400 | 7.33 (11) | 10.46 (16) | +42.7% |
| 1/1000 s, ISO 6400 | 8.47 (12) | 13.44 (19) | +58.7% |

Wide-area AF (S) averaged 10.75 fps over 21 shots at 1/50 s and ISO 400 with R3. All 89 JPEG files across the comparison decoded successfully, with no missing or visibly corrupted frames detected. The two EXPEED 6 processors alternated within each R3 burst, handling 28 of the 56 shots each. No incomplete DMA transfers or timeouts were recorded. Both R2 and R3 showed horizontal brightness variations at 1/1000 s. The cause remains unconfirmed.

**RAW + JPEG Fine with boost on, 1/50 s and ISO 400**

| Shutter | 12-bit NEF | 14-bit NEF |
| --- | ---: | ---: |
| Mechanical | 11.05 (11) | 9.52 (9) |
| Electronic front-curtain | 10.62 (10) | 9.18 (9) |

These R2 measurements count each RAW + JPEG pair as one exposure. All 110 JPEGs and 58 NEFs from 110 exposures in 12 R2 bursts decoded successfully. The processors alternated within each boosted burst, handling 42 and 44 of the 86 shots.

For historical context, the v0.48.0 silent RAW + JPEG Fine tests used the physical shutter button at 1/50 s, f/4, ISO 400 and single-point AF-C. Photo timestamps showed a change from 7.06 to 10.67 fps over 44 boosted shots at 12 bits and from 5.86 to 8.87 fps over 38 boosted shots at 14 bits. The gains above use separate measurements from the internal timer.

<a id="af-burst-en"></a>

### H+ measurements with subject detection

Z 7II, FX, manual exposure, AF-C Auto-area and JPEG Fine. A USB test build simulated one 1.15–1.35 s shutter hold per setting. Rates use the first and last frame-end timestamps. The electronic front-curtain run used 1/50 s at ISO 400. All other runs used 1/1000 s at ISO 6400. A dash marks an untested setting.

| Shutter and detection | Boost OFF (fps) | Boost ON (fps) | ON main / secondary frames |
| --- | ---: | ---: | ---: |
| Silent, detection off | — | 13.37 | 9 / 9 |
| Silent, enhanced people | 7.99 | 13.01 | 10 / 9 |
| Silent, native animal | — | 13.02 | 8 / 8 |
| Silent, enhanced animal Gen4 r6 | 8.00 | 13.02 | 8 / 8 |
| Mechanical, enhanced people | — | 13.64 | 8 / 8 |
| Electronic front-curtain, enhanced people | — | 10.54 | 6 / 7 |

In silent mode, enabling H+ boost added 5.02 fps (about 63%) with either enhanced people or enhanced animal detection. With boost on, these settings ran 0.36 and 0.35 fps slower, respectively, than with detection off.

In each of the two unboosted bursts, the secondary E6 handled two consecutive frames once. During boosted bursts, the extension skipped 57 full-frame face searches and 20 pet detection requests. The secondary E6 was still busy on 3 of 167 checks, so the camera kept the stock interval on those requests.

All 118 JPEGs across eight bursts decoded fully. No damaged or missing files were found. DMA completions matched the file count with no recorded timeouts. Both E6 processors handled 49 boosted photos each and alternated within each boosted burst. No faces or pets were confirmed in the scene. These short bursts measure throughput under detection load. Moving-subject tracking and eye lock remain untested.

### Scope and troubleshooting

- Ordinary H+ photo bursts support JPEG, RAW and RAW + JPEG. Mechanical and front-curtain operation supports 12-bit and 14-bit NEF, shutter speeds slower than 1/320 s and AF areas beyond single-point. Exposure, focus, subject detection, buffer capacity and card speed affect throughput. Short bursts do not predict performance with a full buffer.
- [PR #91](https://github.com/JKWTCN/z7ii-extensions/pull/91) enables faster silent FX readout with subject detection active. Cropped areas keep stock readout timing. The camera uses the stock interval while an earlier detection job finishes on the secondary E6.
- During boosted requests and for about 0.6 seconds after the last request, the secondary E6 prioritizes image readout. The extension pauses full-frame face searches and pet detection. Supplementary eye, bird, aircraft and vehicle detection run on the main E6. The same rules apply to models selected by automatic recognition. Native detection remains active. Extension boxes may update more slowly or briefly disappear.
- Flash, bracketing, multiple exposure, interval shooting, time-lapse, focus shift and captures controlled by another extension retain stock timing. Low buffer space reduces speed. A readout timeout or a DMA end address mismatch on a recognized full-frame layout disables the boost for the rest of the burst.
- If an image has black blocks or discontinuities, or live view fails to return, stop shooting and keep the files. If the menu is available, use **Setup menu → Export log** before the next press or power-off. In `[hplus]`, `first_64` shows up to 64 processor assignments, M for main and S for secondary. `min_request_ms` is the shortest requested interval. Use timestamps to measure speed. Wait for the card access lamp to go out before switching off, then restart and disable the affected boost.
