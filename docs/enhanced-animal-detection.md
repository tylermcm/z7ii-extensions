# 增强动物识别 / Enhanced animal detection

[简体中文](#简体中文) · [English](#english)

## 简体中文

在「照片拍摄菜单 → **增强动物识别**」选择「开」，即可同时启用猫和狗的补检。默认关闭。关闭后仍可使用原厂动物识别。使用 `1.70-r5.1` 宿主，将同一套 `Z72APP.BIN`、`Z72MAIN.BIN`、`Z72SLV.BIN` 和 `Z72SMAIN.BIN` 放在同一张卡的根目录。 [安装说明](quick-start.md#复制模块)

1. 在照片模式选择 AF-S 或 AF-C，打开 **i 菜单 → AF 区域模式**。
2. 上排选择自动区域或宽区域 S、L、C1、C2，下排选择「动物」，按 OK 确认。 [区域选择](photo-af-area.md)
3. 半按快门或按 AF-ON 对焦。原厂候选优先。没有候选时，副 E6 的两阶段模型先定位头部，再检查双眼。锁定双眼时取两眼中点附近作为候选位置。主 E6 要求相同取景区域内的两次有效检测在 180 ms 内位置和大小相近，再平滑候选框并用当前画面复核。 [PR #61](https://github.com/JKWTCN/z7ii-extensions/pull/61)

开关保存在模块加载卡的 `EXTENSIONS/PETMODE.CFG`，FAT32 使用 `Z72EXT/PETMODE.CFG`。升级时原「猫」「狗」均读作「开」，原「关」保持关闭。若需降级后恢复原物种选择，请在重新保存开关前备份该文件。

从 v0.47.0 起，视频拍摄菜单底部也可开启「增强动物识别」。视频默认关闭，独立保存在 `PETMOV.CFG`。使用视频 AF-S、AF-C 或 AF-F，在 i 菜单下排选择「动物」。 [视频 AF 区域选择](photo-af-area.md#视频-af-区域模式)

### v0.49.0 猫狗识别 Gen4 r6

[PR #87](https://github.com/JKWTCN/z7ii-extensions/pull/87) 更新了寻找猫狗头部的第一阶段模型。首选位置未达到联合评分门槛时，模型可再检查一个相距至少 48 像素的候选位置。已锁定双眼时，维持锁定所需的联合评分低于首次锁定。主核采样的最短间隔从 65 ms 缩短到 38 ms。取景区域不变且结果仍在有效期内时，允许漏检一帧，提交前仍用当前画面复核。

在「设定菜单 → 导出日志」的 `[pet_af]` 段可查看 `model=Gen4 r6`。`dbg_eye_lock` 记录模型锁定双眼的次数，`applied` 记录主核复核后向原厂 AF 提交候选的次数。

#### 第一阶段离线对比

PR 作者 ADTouGou 用三个随机种子（42、100、2026）对比原训练方案和新版 QFL 训练方案。下表只评估第一阶段的候选检测，镜头合焦还会受后续双眼定位、跟踪和镜头驱动影响。

| 指标 | 原训练方案 | QFL |
| --- | ---: | ---: |
| 测试集 AP50 | 0.5155 | 0.5447 |
| 召回率 R50@5 | 46.3% | 49.4% |
| COCO 误报率 | 4.7% | 4.5% |

#### 同图回放

从旧版曾出框的照片中选取 2 张猫和 2 张狗的照片，另加 1 张纯灰图。电脑定点回放使用相同的 384 × 256 灰度图，每张连续提交两次，按不同图片计数。

| 输出 | 更新前 | Gen4 r6 |
| --- | ---: | ---: |
| 猫狗候选框 | 3/4 | 3/4 |
| 双眼锁定 | 0/4 | 1/4 |
| 纯灰图出框 | 0/1 | 0/1 |

新增的双眼锁定来自猫照片 COCO 650。Z 7II（1.70-r5.1）通过 USB 回放新版模型，10 次请求的出框和双眼锁定结果均与电脑一致。回放直接调用猫狗模型，样本经过挑选，无法据此推算实拍命中率或连续追焦表现。

本次机内回放使用合入 #84 前的 v0.49.0 组合包（`1a20ffa1` 加 #86、#87）。连同[鸟类回放](bird-af.md#v0490)的 14 次请求，副核共回复 24 次，最长往返 67 ms，无超时。

### v0.48.0 双眼锁定

副 E6 用第一阶段 v8 寻找猫狗头部，再用第二阶段的两个分支分别预测头框和双眼。左右眼得分都达到锁定门槛、两个峰值相距至少 5 格时，眼距下限可从裁切边长的约 1/4 放宽至 1/5，仍须至少相隔 10 像素。两眼都要通过可见性检查，垂直间距不能大于水平间距。识别区域边界变化时会清空旧眼点。 [PR #79](https://github.com/JKWTCN/z7ii-extensions/pull/79)

在「设定菜单 → 导出日志」的 `[pet_af]` 段查看 `model=gen4_twostage_s1v8_s2v9b_r2`。比较同次开机前后两份日志的计数差值，`dbg_eye_ran` 是眼部推理次数，`dbg_eye_lock` 是模型锁定双眼的次数，`applied` 是主核复核后提交给原厂 AF 的候选次数。

#### Z 7 II 机内回放

通过 USB 将同一批静态照片送进相机，比较 #79 原版与调整眼锁条件后的 R2。每种尺寸按输入内容去重后各有 21 个样本，包含原图、局部裁切和对照图。表中按不同输入计数。

| 输入 | 两版均检出的样本数 | 原版眼锁 | R2 眼锁 |
| --- | ---: | ---: | ---: |
| 照片 384×256 | 7 | 2 | 2 |
| 视频 384×216 | 5 | 0 | 3 |

每版计时 220 次，均无超时或跳过。R2 平均副核推理 24.92 ms，主副核平均往返 29.77 ms。视频尺寸新增的 3 个眼锁来自同一张狗图的两种构图和一张猫图。静态回放只能验证模型输出和机内耗时，运动追焦和镜头合焦率仍需实拍评估。

### v0.45.0 实机记录

已在 Z 7 II 上验证。通过「设定菜单 → 导出日志」查看 `[pet_af]`。模型标识为 `gen4_twostage_s1v8_s2v8`，开启时为 `mode=on`。同次开机的计数累计，两份快照取最后一份。

副核完成 81 次推理，平均 22.66 ms，主副核平均往返 29.76 ms，超时 0 次。模型记录了 2 次眼部锁定和 2 个有效候选，连续两帧确认和提交给原厂 AF 均为 0 次。这组数据无法衡量实际合焦率。

### v0.44.0 实机记录

Gen3 使用独立的猫、狗模式。 [PR #48](https://github.com/JKWTCN/z7ii-extensions/pull/48)

| 模式 | 副核完成次数 | 平均副核推理 | 有效头框 | 两帧确认 / 提交 |
| --- | ---: | ---: | ---: | ---: |
| 猫 | 88 | 34.0 ms | 0 | 0 / 0 |
| 狗 | 48 | 34.8 ms | 2 | 0 / 0 |

猫狗两档均无副核超时。这组日志确认 Gen3 在实机运行，补框收益仍待专项验证。训练数据说明见 [模型资料](../tools/pet_af/README.md)。

### v0.43.0 实机记录

Z 7 II 日志确认猫、狗模式都提交过补检候选。狗模式触发 5 次模型眼锁，猫模式运行了眼部模型，尚未触发眼锁。

| 模式 | 副核响应 | 两帧确认 | 提交原厂 AF | 模型眼锁 |
| --- | ---: | ---: | ---: | ---: |
| 猫 | 963 | 7 | 3 | 0 |
| 狗 | 527 | 10 | 9 | 5 |

模型眼锁会把双眼中点作为头框中心。日志没有逐帧关联眼锁与提交结果，尚无法确认实际眼部合焦收益。实机记录未区分 R14 和 R14b，贴边收缩与小目标收益仍待专项验证。可通过「设定菜单 → 导出日志」查看 `[pet_af]` 段。

### v0.42.0 实机截图 / v0.42.0 camera screenshot

<img src="images/enhanced-animal-detection/shooting-menu.png" alt="照片拍摄菜单中的增强动物识别，当前设为 ON / Enhanced animal detection set to ON in the Photo Shooting Menu" width="480">

### v0.42.0 定点回放

在 #28 的 747 张 Oxford-IIIT Pet 头框验证图上，以 Q9 门槛 −616 比较原版回放和机内 ARM 实现。747 个分数逐张一致，过门槛的 251 个框坐标逐一一致。正确框要求 IoU ≥ 0.5。 [PR #28](https://github.com/JKWTCN/z7ii-extensions/pull/28) · [离线试跑](https://github.com/JKWTCN/z7ii-extensions/blob/6070254205f48f8d97e5172b027ec75cd0886025/tools/pet_af/RESULTS.md)

| 样本 | 过门槛 | 正确头框 | 召回率 |
| --- | ---: | ---: | ---: |
| 全部 747 张 | 251 | 151 | 20.21% |
| 猫 228 张 | 88 | 61 | 26.75% |
| 狗 519 张 | 163 | 90 | 17.34% |
| 头框长边 16 至不足 64 px，77 张 | 15 | 0 | 0.00% |
| 头框长边至少 64 px，670 张 | 236 | 151 | 22.54% |

### v0.42.0 实机计时

| 测试路径 | 次数 | 平均 | 最大 |
| --- | ---: | ---: | ---: |
| 初版主 E6 推理 | 216 | 43.22 ms | 166.17 ms |
| 副 E6 实际推理 | 295 | 15.32 ms | 39.03 ms |
| 副 E6 请求往返 | 295 | 28.45 ms | 73.22 ms |

Z 7 II 实机确认了副核推理与往返计时，295 次完成的请求中返回的头框为 0。补检带来的对焦收益仍待验证。设定菜单的「导出日志」在 `[pet_af]` 段记录 `slave_*` 推理计时、`peer_*` 往返计时、`valid_heads`、`confirmed` 和 `applied`。计时单位为微秒。

## English

Choose **Photo Shooting Menu → Enhanced animal detection → On** to enable supplementary detection for both cats and dogs. The default is Off. Nikon animal detection remains available when the enhancement is off. Use host `1.70-r5.1` and copy `Z72APP.BIN`, `Z72MAIN.BIN`, `Z72SLV.BIN` and `Z72SMAIN.BIN` from the same package to the root of one card. [Installation guide](quick-start.md#copy-the-module)

1. In photo mode, select AF-S or AF-C and open **i menu → AF-area mode**.
2. Select Auto-area or Wide-area S, L, C1 or C2 in the top row. Select Animals in the bottom row and press OK. [AF-area selection](photo-af-area.md#english)
3. Half-press the shutter-release button or press AF-ON. Nikon candidates take priority. When there are none, the two-stage model on the second EXPEED 6 locates the head and checks both eyes. An eye lock places the candidate near their midpoint. The main processor requires two detections with similar positions and sizes in the same area within 180 ms. It smooths the box and checks it against the current frame before submission. [PR #61](https://github.com/JKWTCN/z7ii-extensions/pull/61)

The module card stores the switch in `EXTENSIONS/PETMODE.CFG` or `Z72EXT/PETMODE.CFG` on FAT32. Existing Cat and Dog settings both load as On. Off stays off. To preserve a species selection for an older version, back up this file before saving the switch again.

Starting with v0.47.0, the Movie Shooting Menu also offers **Enhanced animal detection**. It defaults to Off and saves separately in `PETMOV.CFG`. In movie AF-S, AF-C or AF-F, select Animals in the bottom row of the i menu’s AF-area selector. [Movie AF areas](photo-af-area.md#movie-af-area-mode)

### v0.49.0 Gen4 r6

[PR #87](https://github.com/JKWTCN/z7ii-extensions/pull/87) updates the first stage that locates cat and dog heads. If the best candidate falls below the joint score threshold, the detector can check a second candidate at least 48 pixels away. Keeping an existing eye lock requires a lower joint score than acquiring one. The minimum sampling interval drops from 65 ms to 38 ms. The main processor can retain a confirmed track for one missed detection in the same view while the result is still valid. It checks the current frame before submitting a candidate.

Choose **Setup Menu → Export log** and check for `model=Gen4 r6` in `[pet_af]`. The `dbg_eye_lock` counter tracks model eye locks. The `applied` counter tracks candidates submitted to Nikon AF after validation.

#### Offline first-stage comparison

PR author ADTouGou compared the original training method with QFL using three random seeds (42, 100 and 2026). These results cover first-stage detection only. Eye localization, tracking and lens movement also affect focus.

| Metric | Original training | QFL |
| --- | ---: | ---: |
| Test AP50 | 0.5155 | 0.5447 |
| Recall R50@5 | 46.3% | 49.4% |
| COCO false positive rate | 4.7% | 4.5% |

#### Matched replay

Desktop replay used the same two cat and two dog photos that had previously produced boxes, plus a plain gray control. Each 384 × 256 grayscale image was submitted twice and counted once.

| Output | Before | Gen4 r6 |
| --- | ---: | ---: |
| Cat or dog candidate box | 3/4 | 3/4 |
| Eye lock | 0/4 | 1/4 |
| Box on plain gray control | 0/1 | 0/1 |

The new eye lock came from cat photo COCO 650. USB replay on a Z 7II (1.70-r5.1) matched the updated desktop model on box presence and eye lock for all 10 requests. Replay called the pet detector directly. This small, selected sample cannot establish real-world focus accuracy or tracking performance.

The camera ran the v0.49.0 build from before #84 (`1a20ffa1` with #86 and #87). Including the 14 [bird replay](bird-af.md#v0490) requests, the second processor answered all 24 requests. The longest round trip took 67 ms.

### v0.48.0 eye lock

The second EXPEED 6 uses v8 to locate a cat or dog head. Separate branches in the second stage predict the head box and eye positions. When both eyes meet the lock threshold and their peaks are at least five cells apart, the minimum spacing can drop from roughly one quarter to one fifth of the crop width, with a 10-pixel floor. Both eyes must pass the visibility check. Vertical separation must stay within the horizontal separation. Changing the detection area boundaries clears previous eye positions. [PR #79](https://github.com/JKWTCN/z7ii-extensions/pull/79)

Choose **Setup Menu → Export log** and look for `model=gen4_twostage_s1v8_s2v9b_r2` in `[pet_af]`. Compare two snapshots from the same session. The changes in `dbg_eye_ran`, `dbg_eye_lock` and `applied` count eye-stage runs, model eye locks and candidates submitted to Nikon AF after validation, respectively.

#### On-camera replay on a Z 7 II

The camera replayed the same still images over USB with the original #79 model and the R2 eye-lock rules. Each resolution had 21 distinct inputs after deduplication, including full images, crops and controls. The table counts distinct inputs.

| Input | Detected by both versions | Original eye locks | R2 eye locks |
| --- | ---: | ---: | ---: |
| Photo 384×256 | 7 | 2 | 2 |
| Movie 384×216 | 5 | 0 | 3 |

Each version completed 220 timed requests with zero skips or timeouts. R2 averaged 24.92 ms for inference and 29.77 ms for the round trip. The three new movie-size locks came from two views of one dog photo and one cat photo. This replay measures model output and timing. Tracking moving subjects and measuring focus accuracy require live shooting.

### v0.45.0 camera results

Verified on a Z 7 II. Choose **Setup Menu → Export log** and look for `model=gen4_twostage_s1v8_s2v8` and `mode=on` in `[pet_af]` when enabled. Counters accumulate during a session. The figures below use the final snapshot.

The second processor completed 81 inferences with no timeouts. Inference averaged 22.66 ms and round trips averaged 29.76 ms. The model recorded two eye locks and two valid candidates. None passed two-frame confirmation or reached Nikon AF in this sample. These counters cannot establish focus accuracy.

### v0.44.0 camera results

The cat model completed 88 companion inferences, averaging 34.0 ms, with no valid head boxes. The dog model completed 48, averaging 34.8 ms, with two valid head boxes. Neither mode produced a confirmed candidate or a companion timeout in this sample. See the [model notes](../tools/pet_af/README.md) for training data.

Camera logs recorded three Cat submissions and nine Dog submissions to Nikon AF. The Dog model passed its eye-lock check five times, while the Cat model ran the eye stage without reaching the threshold. The eye check places the head-box center between the two eyes. These logs do not identify individual eye-lock submissions or verify focus on an eye. They also do not distinguish the exact R14 and R14b builds, so the edge-box and small-target changes still need specific verification. Use **Setup Menu → Export log** to read `[pet_af]`.

### v0.42.0 results

On the 747 Oxford-IIIT Pet validation images with head annotations, the earlier PR replay and the camera ARM implementation matched every Q9 score and every accepted box at the −616 threshold. They accepted 251 frames and localized 151 head boxes at IoU ≥ 0.5, for 20.21% recall. Recall was 26.75% for cats, 17.34% for dogs, and 0.00% for heads whose long side was 16 to under 64 pixels. [PR results](https://github.com/JKWTCN/z7ii-extensions/blob/6070254205f48f8d97e5172b027ec75cd0886025/tools/pet_af/RESULTS.md)

On a Z 7 II, the first build averaged 43.22 ms over 216 main-processor runs. The second processor averaged 15.32 ms for inference and 28.45 ms round trip over 295 completed requests. Those requests returned zero head candidates. On-camera focusing benefits remain unverified. **Export log** records separate inference and round-trip timings in microseconds and includes candidate validation, confirmation, and submission counts in `[pet_af]`.
