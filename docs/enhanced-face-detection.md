# 增强人脸识别 / Enhanced face detection

在照片拍摄菜单的「自定义宽区域 AF」之后选择「增强人脸识别」，使用原厂 ON/OFF 子菜单。首次使用时为 ON。保存后的选择随加载卡保留，配置文件名为 `PEOPLEAF.CFG`。FAT32 卡使用 `Z72EXT`，exFAT 卡使用 `EXTENSIONS`。 [配置目录](quick-start.md#配置目录)

在照片模式下选择 AF-S 或 AF-C，可使用「自动区域 AF（人物）」「宽区域 AF（L－人物）」，或将 C1／C2 的「主体识别」设为「人物」。宽区域补检只接受中心位于当前对焦区域内的候选。移动或调整区域后，扩展会丢弃旧区域的结果。

## 视频模式

从 v0.47.0 起，视频拍摄菜单底部也有「增强人脸识别」，默认 ON，使用独立的 `PEOPMOV.CFG`。在视频 AF-S、AF-C 或 AF-F 下选择人物自动区域、宽区域 S／L，或主体设为人物的 C1／C2。已在 4K 29.97p、AF-F 的待机与录像测试中验证头部补检和眼点写回。 [视频 AF 区域选择](photo-af-area.md#视频-af-区域模式)

## v0.46.0 双处理器补眼

原厂尚未检出人脸时，副 E6 的两个核心分担全画面搜索。检测到人头或人脸后，模型在同一帧内细化位置并寻找眼点。移动中的候选会在当前画面复核，超过 180 ms 的结果会被丢弃。

原厂只找到一张脸且缺少眼点时，扩展只处理脸部的 48 × 48 灰度图。副 E6 空闲时负责补眼，忙于整帧搜索时由主 E6 同时处理。相机刚找到人脸时，扩展可先用上一帧的候选补眼，前提是脸框位置、尺寸和画面纹理仍匹配。保留原厂已有的眼点，无需手动选择处理器。

使用 `1.70-r5.1` 宿主时，将同一套 `Z72APP.BIN`、`Z72MAIN.BIN`、`Z72SLV.BIN`、`Z72SMAIN.BIN` 一起更新到同一张卡的根目录。请勿混用新旧文件。

## 按帧唤醒 / Wake on frame arrival

增强人脸识别的主 E6 工作任务在合格帧进入处理队列后唤醒，空闲时阻塞等待。事件创建失败或等待出错时，任务恢复定时检查。基于 v0.44.0 的 Z 7 II 实机验收包记录了 326 次唤醒，最长一次等待 16.084 秒，轮询回退为 0 次。

The main EXPEED 6 worker for Enhanced Face Detection wakes when an eligible frame is queued and blocks while idle. It falls back to timed checks if event creation or waiting fails. A Z 7 II test build based on v0.44.0 recorded 326 wakes, a longest wait of 16.084 seconds, and zero polling fallbacks.

## 历史模型（v0.43.0 及以前）

相机优先使用原厂结果。原厂没有给出脸框时，联合模型查找人头和人脸，优先采用可用的头框。主 E6 上的独立人眼模型保留原厂已有的眼框，只提交仍与当前画面匹配的近期结果。

- **侧脸或一只眼被遮挡**时，如果原厂给出一张脸且没有眼点，或扩展找到高置信度脸框，扩展可尝试补一只眼。它会把局部图像水平翻转再定位一次，两个结果的位置一致才提交单眼。
- **背影或只有头框**时，扩展仍要求双眼通过检查才补眼。低置信度的脸框也要通过双眼确认才能提交。取景时可能只显示人物框。

副 E6 的两个核心按行分担联合模型的卷积计算，使用 ARM 整数双乘加指令 SMLAD。没有适配的副模块时，主 E6 在后台运行联合检测。

从 v0.37.0 开始，头脸联合模型使用 16 通道特征金字塔（FPN），在常规检测没有找到可用候选时，再检查分辨率更高的特征图。人头训练加入了 HollywoodHeads 的 24,000 帧电影画面。人脸和独立人眼模型继续使用对应的脸框和眼点标注。

原厂没有返回脸框、识别图像偏暗时，扩展会提高模型输入的亮度。取景显示、曝光和照片不受影响。宽区域内，扩展可在 384×256 灰度图上沿水平和垂直方向各搜索最多 8 像素，按匹配位置同步移动补检框和眼点。位置校验使用原始灰度，结果超过 180 毫秒或中心移出区域时丢弃。

v0.40.0 更新了头脸联合模型的权重，沿用 16 通道 FPN。扩展根据亮度补偿前的取景平均灰度，分档调整弱光输入补偿、人头检测阈值和候选框定位。请成对更新主、副模块。 [定点回放对比](#v0400)

## 历史回放对比 / Historical replay comparison

以下比较 v0.36.0 和 v0.37.0。普通人像回放把同一批相机记录的原厂结果与各版本的补检结果合并。每张图只统计一次，最后一行按眼框个数统计。回放反映候选和定位表现，实机显示、追焦和合焦还取决于相机后续处理。

| 同一批 256 张 USB 灰度人物图 | v0.36.0 | v0.37.0 | 变化 |
| --- | ---: | ---: | ---: |
| 有人脸框或人头框的图像 | 222 | 227 | +5 |
| 有至少一个眼框的图像 | 200 | 201 | +1 |
| 有两个眼框的图像 | 191 | 193 | +2 |
| 至少一只眼定位正确的图像 | 197 | 198 | +1 |
| 双眼都定位正确的图像 | 180 | 181 | +1 |
| 定位错误的眼框数 | 14 | 15 | +1 |

另测的 32 张背景裁块，两个版本均未出框。

### 困难场景专项回放 / Difficult scenes

**低亮度模拟**将同一批 256 张人物图的灰度值降至约四分之一。仅运行各版本的扩展补检，不叠加原厂结果。通过复核的人物框从 3 张增至 134 张，至少一只眼定位正确的从 1 张增至 56 张。结果包括模型和输入亮度补偿的共同作用。模拟没有覆盖真实暗光下的噪声和失焦。

| 人头检测 | 样本数 | v0.36.0 命中 | v0.37.0 命中 | 变化 |
| --- | ---: | ---: | ---: | ---: |
| 侧脸 | 528 | 52 | 78 | +26 |
| 疑似背影 | 151 | 13 | 27 | +14 |
| 遮挡人头 | 1,200 | 81 | 113 | +32 |
| 小人头（8–15 px） | 1,049 | 37 | 39 | +2 |
| 小人头（16–31 px） | 1,874 | 804 | 844 | +40 |

表中按原始灰度单独比较定点人头检测分支，关闭输入亮度补偿，不叠加原厂识别或人脸分支。部分样本也用于开发调优。

- 侧脸与疑似背影由 COCO 人体关键点筛选，朝向和头框为估计值。遮挡组使用 CrowdHuman 标注。三组均以指定目标为准，预测中心偏差小于参考框宽的 35%，宽度在参考框宽的 0.5 至 1.8 倍之间，且满足相机的候选尺寸限制，才计为命中。
- 小人头按 384×256 图像中最大有效标注框的短边分组。预测框宽须为 16–128 px、高须为 2–192 px，且与有效标注的交并比至少为 0.5。两组错框分别从 73 增至 83、从 191 增至 209。

**单眼补检**使用已裁好的 528 张单眼可见图像。只提交一只眼且位置正确的从 30 张增至 74 张，位置错误的从 3 张增至 9 张，输出双眼的从 4 张增至 5 张。另测的 151 张疑似背影裁块中，眼点误报从 1 张降至 0 张。实际取景还需先取得符合条件的脸框。

## 运行日志 / Camera log

通过「设定菜单 → 导出日志」查看 `[people_af]`。`worker` 和 `eye_worker` 分别表示整帧任务和独立补眼任务是否已启动。`head_runs`、`eye_runs` 记录整帧调用和完成的独立补眼次数，`detect_avg_ms`、`eye_avg_ms` 为相应的平均耗时。补眼耗时包含裁剪和跨核等待。`head_frames`、`eye_frames` 表示扩展实际写入候选的帧数，不能用于计算镜头合焦率。

## English

In the Photo Shooting Menu, open **Enhanced face detection** below **Custom wide-area AF** and choose ON or OFF. It starts ON on first use. The selection is saved to `PEOPLEAF.CFG` on the module card in `Z72EXT` for FAT32 or `EXTENSIONS` for exFAT. [Settings folder](quick-start.md#settings-folder)

In photo AF-S or AF-C, select **Auto-area AF (people)**, **Wide-area AF (L-people)**, or C1/C2 with **Subject detection** set to **People**. In wide-area modes, candidate centers must fall inside the active area. Moving or resizing the area discards results from the old area.

### Movie mode

Starting with v0.47.0, **Enhanced face detection** is also available at the bottom of the Movie Shooting Menu. It defaults to ON and saves separately in `PEOPMOV.CFG`. Use movie AF-S, AF-C or AF-F with People selected in Auto-area, Wide-area S/L or C1/C2. Camera tests verified supplemental head and eye output in standby and recording at 4K 29.97p in AF-F. [Movie AF areas](photo-af-area.md#movie-af-area-mode)

### Dual-processor eye detection in v0.46.0

When Nikon finds no face, the two cores of the companion EXPEED 6 share the full-frame search. The detector refines a candidate head or face and locates eyes in the same frame. The module checks motion against the current image and discards results older than 180 ms.

When Nikon finds one face with a missing eye point, the module processes a 48 × 48 grayscale crop. The companion normally handles this step. While it searches a full frame, the main processor can work on the crop in parallel. A recent full-frame result can supply an eye point for a newly detected face only if its position, size and texture still match. Nikon's existing eye points take priority. Processor selection is automatic.

With host `1.70-r5.1`, copy `Z72APP.BIN`, `Z72MAIN.BIN`, `Z72SLV.BIN` and `Z72SMAIN.BIN` from the same package to the root of one card. Keep all four files together when updating.

### Earlier models through v0.43.0

When the camera finds no face, a single model searches for both heads and faces, preferring a usable head box. The separate eye model on the main EXPEED 6 preserves existing stock eyes. With a single stock face lacking eye points or a high-confidence supplemental face, it can add one visible eye after confirming its location in a horizontally flipped crop. Head-only detections still require a pair to add eyes. Low-confidence faces require two eyes for acceptance.

Both cores of the second EXPEED 6 share convolution rows using ARM SMLAD instructions. Without a compatible companion, the main processor runs the joint detector in the background.

The 16-channel feature pyramid in v0.37.0 adds a finer detection pass when the coarse pass finds no usable candidate. Head training included 24,000 frames from HollywoodHeads. When the camera returns no face, the extension can brighten a dark input for inference without changing live view, exposure or photographs. In wide-area modes, it checks the original grayscale image for motion up to eight pixels along each axis and shifts the supplemental box and eye points together. Results expire after 180 ms.

v0.40.0 updates the joint head and face weights and retains the 16-channel feature pyramid. It uses the mean live-view grayscale level before correction to choose low-light input compensation, head detection thresholds, and box adjustments. Update both modules together. [Fixed-point replay comparison](#v0400)

On 256 grayscale images with the same recorded stock detections, v0.36.0 and v0.37.0 produced 222 and 227 images with a head or face box. At least one eye was correctly located in 197 and 198 images, and both eyes in 180 and 181. Incorrect eye boxes increased from 14 to 15. Neither version produced boxes on 32 background crops.

When grayscale values were reduced to one quarter and stock results excluded, the number of images with an accepted box rose from 3 to 134. Correct localization of at least one eye rose from 1 to 56. This simulation includes the new input correction and does not reproduce sensor noise or lens defocus.

The [head detector comparison](#困难场景专项回放--difficult-scenes) uses unmodified grayscale inputs without stock results or brightness correction. Hits increased from 52 to 78 of 528 profiles, 13 to 27 of 151 likely rear views and 81 to 113 of 1,200 occluded heads. COCO keypoints provided approximate poses and head locations. Hits in the 8–15 and 16–31 px groups rose from 37 to 39 and 804 to 844. Incorrect boxes also rose from 73 to 83 and 191 to 209. Some samples informed tuning.

On 528 single-eye crops, correct single-eye results increased from 30 to 74 and incorrect ones from 3 to 9. These replay results do not measure lens focus or tracking.

Choose **Setup Menu → Export log** and open `[people_af]`. The `worker` and `eye_worker` fields report which tasks started. The `head_runs` and `eye_runs` counters cover full-frame attempts and completed eye-only requests. The corresponding mean times are `detect_avg_ms` and `eye_avg_ms`. Eye-only timing includes cropping and communication. The `head_frames` and `eye_frames` counters record frames where the extension supplied candidates. Lens focus accuracy needs a separate check.

## 训练 / Training

[两阶段人物模型训练与定点导出 / Two-stage training and fixed-point export](../tools/people_twostage/README.md) · [数据准备 / Dataset preparation](af-model-training.md)

## 版本更新 / Version history

### v0.46.0

合入 [nie-yuki 的 PR #70](https://github.com/JKWTCN/z7ii-extensions/pull/70)，扩大远近人脸的检测范围，并将框位置和眼点分开预测。新增双 E6 动态补眼和移动校正。一次 Z 7II 实机验收中，208 次独立补眼平均用时 18 ms，其中副 E6 完成 187 次，主 E6 完成 21 次。9 个成功补眼样本从采集到首次写回的中位时间为 33 ms。该次记录没有补写头框。

Integrated [PR #70 by nie-yuki](https://github.com/JKWTCN/z7ii-extensions/pull/70) to cover a wider range of face sizes and predict boxes and eyes separately. Added automatic eye workload sharing and motion correction. In one Z 7II test, 208 completed eye-only requests averaged 18 ms. The companion handled 187 and the main processor handled 21. The nine distinct samples that supplied eye points had a median of 33 ms from capture to first submission. No supplemental head boxes were submitted in that run.

### v0.44.0

[PR #49](https://github.com/JKWTCN/z7ii-extensions/pull/49) 引入两阶段定点人物模型。一次实机记录中，353 次补检平均用时 51 ms，峰值 120 ms，扩展在 4 帧写入头框、12 帧写入眼框。

[PR #49](https://github.com/JKWTCN/z7ii-extensions/pull/49) introduced the two-stage fixed-point detector. One camera run recorded 353 searches averaging 51 ms with a peak of 120 ms. The extension supplied head boxes in four frames and eye boxes in twelve.

### v0.41.0

更新 16 通道 FPN 头脸联合权重和常规、弱光门限。[权重提交 #30（e9df573）](https://github.com/JKWTCN/z7ii-extensions/pull/30)

Updated the 16-channel FPN head/face weights and normal- and low-light thresholds.

表中两版使用同一批 384 × 256 灰度图和各自的阈值，运行定点 C 推理。框召回按候选框与标注的 IoU ≥ 0.50 统计。

Both versions use the same 384 × 256 grayscale inputs, fixed-point C inference and their own thresholds. Box recall measures proposals with IoU ≥ 0.50.

| 指标 / Metric | v0.40.0 | v0.41.0 #30 |
|---|---:|---:|
| CrowdHuman 人头 原灰度 框命中 / CrowdHuman head hits, original | 1,543/4,002（38.56%） | 1,644/4,002（41.08%） |
| CrowdHuman 人头 原灰度 错框 / CrowdHuman wrong head boxes, original | 368/4,002（9.20%） | 598/4,002（14.94%） |
| CrowdHuman 人头 ¼ 灰度 框命中 / CrowdHuman head hits, quarter | 1,453/4,002（36.31%） | 1,541/4,002（38.51%） |
| CrowdHuman 人头 ¼ 灰度 错框 / CrowdHuman wrong head boxes, quarter | 306/4,002（7.65%） | 484/4,002（12.09%） |
| WIDER FACE 人脸 原灰度 框命中 / WIDER FACE hits, original | 1,077/3,000（35.90%） | 1,170/3,000（39.00%） |
| WIDER FACE 人脸 原灰度 错框 / WIDER FACE wrong boxes, original | 343/3,000（11.43%） | 241/3,000（8.03%） |
| WIDER FACE 人脸 ¼ 灰度 框命中 / WIDER FACE hits, quarter | 1,014/3,000（33.80%） | 1,071/3,000（35.70%） |
| WIDER FACE 人脸 ¼ 灰度 错框 / WIDER FACE wrong boxes, quarter | 287/3,000（9.57%） | 198/3,000（6.60%） |
| COCO 无人图 原灰度 出框 / Detections on COCO images without person labels, original | 113/1,500（7.53%） | 51/1,500（3.40%） |
| COCO 无人图 ¼ 灰度 出框 / Detections on COCO images without person labels, quarter | 78/1,500（5.20%） | 43/1,500（2.87%） |

CrowdHuman 和 WIDER FACE 只纳入至少一个可用、宽高均达到 8 px 的对应标注。固定使用该数据集对应的人头或人脸分支。¼ 灰度先把同帧亮度降至四分之一，再经过各版本的机内亮度补偿。错框表示有候选但与所有可用标注均未达到 IoU 0.50。COCO 背景使用固定种子抽取无人类别标注的图，运行头脸联合选择。

CrowdHuman evaluates head boxes and WIDER FACE evaluates face boxes on images with an eligible label at least 8 px wide and tall. Quarter-grayscale inputs are scaled before the camera's brightness compensation. Wrong boxes match no eligible label. The COCO sample uses a fixed seed and images without person labels, evaluated with joint head/face selection.

实机 `[people_af]` 记录了 437 次检测，其中 433 次使用了副 E6 双核。检测平均 57 ms，峰值 153 ms。

The on-camera `[people_af]` log recorded 437 detection attempts, 433 of which reported dual-core operation on the second processor. Detection averaged 57 ms and peaked at 153 ms.

### v0.40.0

v0.40.0 的头脸联合模型使用保留校准、测试及其他专项分区后可用于训练的全部样本，包括 HollywoodHeads 216,719 帧、CrowdHuman 14,200 张和 WIDER FACE 10,603 张。该方案已通过 Z 7 II 实机验证。

两个版本在同一套独立测试集上运行各自的定点补检流程。HollywoodHeads 和 CrowdHuman 统计人头，WIDER FACE 统计人脸。模拟弱光把同一张图的灰度降至约四分之一。每图最多计一个候选，与有效标注的 IoU 至少为 0.5 算命中。有有效标注的图上出框却未匹配计为错框，纯背景出框另计。

The v0.40.0 joint model used all samples available for training after reserving calibration, test, and other evaluation splits. That covered 216,719 HollywoodHeads frames, 14,200 CrowdHuman images, and 10,603 WIDER FACE images. The configuration passed on-camera testing on a Z 7 II.

Each version ran its own fixed-point detector on the same held-out images. HollywoodHeads and CrowdHuman measure heads, and WIDER FACE measures faces. Simulated low light reduces the grayscale values to approximately one quarter. Replay counts up to one candidate per image. A candidate is a hit at IoU ≥ 0.5 with an eligible annotation. A box that fails to match on an image with eligible annotations counts as a wrong box. Background detections are counted separately.

| 测试集 / Test set | 输入 / Input | v0.39.3 命中 / 错框 / 背景<br>Hits / Wrong boxes / Background | v0.40.0 命中 / 错框 / 背景<br>Hits / Wrong boxes / Background |
| --- | --- | ---: | ---: |
| CrowdHuman | 原灰度 / Original | 1,536 / 400 / 85 | 1,554 / 384 / 94 |
| CrowdHuman | 约 ¼ 灰度 / Approx. ¼ | 1,436 / 308 / 64 | 1,455 / 306 / 54 |
| HollywoodHeads | 原灰度 / Original | 326 / 52 / — | 340 / 51 / — |
| HollywoodHeads | 约 ¼ 灰度 / Approx. ¼ | 161 / 20 / — | 314 / 33 / — |
| WIDER FACE | 原灰度 / Original | 1,098 / 409 / 108 | 1,099 / 349 / 84 |
| WIDER FACE | 约 ¼ 灰度 / Approx. ¼ | 996 / 357 / 93 | 1,043 / 297 / 76 |

CrowdHuman 模拟弱光多命中 19 张、少 2 个错框。HollywoodHeads 模拟弱光多命中 153 张、增加 13 个错框。CrowdHuman 和 WIDER FACE 分别另测了 4,043 和 3,389 个背景视图。回放衡量候选框检测和定位，实机追焦和合焦取决于相机后续处理。

In simulated low light, CrowdHuman gained 19 hits and had 2 fewer wrong boxes. HollywoodHeads gained 153 hits and had 13 more wrong boxes. The CrowdHuman and WIDER FACE runs included 4,043 and 3,389 separate background views, respectively. Replay measures candidate detection and localization. Tracking and lens focus also depend on the camera’s subsequent processing.

### v0.37.0

- 更新头脸联合模型与独立人眼模型，增加偏暗输入的亮度补偿和宽区域补检框的移动校正。保留原厂识别优先和已有眼点。
- Updated the joint head and face model and the separate eye model. Added brightness correction for dark inputs and motion correction for supplemental wide-area boxes. Stock detections and existing eye points retain priority.

#### 实机取景 / Live-view examples

| 眼部识别框 / Eye detection box | 人物识别框 / Subject detection box |
| --- | --- |
| ![宽区域取景中，眼镜一侧显示小黄框 / Small yellow box over one lens of the glasses in wide-area live view](images/enhanced-face-detection-z72s0030.png) | ![同一画面中，人物头部显示较大的黄色识别框 / Larger yellow detection box around the person’s head in the same scene](images/enhanced-face-detection-z72s0031.png) |

### v0.36.0

- 针对侧脸、背影、遮挡及小人头重新训练，增加可见单眼的镜像复核。
- Retrained for profiles, rear views, occlusion and small heads. A mirrored crop helps confirm a single visible eye.
- 人脸和人头改用联合模型，独立人眼模型在主 E6 上运行。修正人物识别回调位置，支持副 E6 双核推理，导出日志增加检测和眼点定位耗时。
- Combined face and head detection in one model, kept eye localization on the main EXPEED 6, corrected AF callback routing and added dual-core inference on the companion processor. Exported logs now include detection and eye localization times.

### v0.34.0

- 新增「宽区域 AF（L－人物）」和主体识别设为「人物」的 C1／C2 支持。移动或调整对焦区域后，丢弃旧区域的补检结果。
- Added support for Wide-area AF (L-people) and C1/C2 with People selected. Moving or resizing the focus area discards supplemental results from the previous area.

### v0.33.2

- 新增「增强人脸识别」，默认启用，可在人像自动区域 AF 中补充人头和眼睛候选。
- Added Enhanced face detection, enabled by default, to supplement head and eye candidates in Auto-area AF (people).
