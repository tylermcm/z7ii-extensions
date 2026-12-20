# 增强人脸识别 / Enhanced face detection

在照片拍摄菜单底部选择「增强人脸识别」，使用原厂 ON/OFF 子菜单。首次使用时为 ON。保存后的选择随加载卡保留，配置文件名为 `PEOPLEAF.CFG`。FAT32 卡使用 `Z72EXT`，exFAT 卡使用 `EXTENSIONS`。 [配置目录](quick-start.md#配置目录)

在照片模式下选择 AF-S 或 AF-C，可使用「自动区域 AF（人物）」「宽区域 AF（L－人物）」，或将 C1／C2 的「主体识别」设为「人物」。宽区域补检只接受中心位于当前对焦区域内的候选。移动或调整区域后，扩展会丢弃旧区域的结果。

相机优先使用原厂结果。原厂没有给出脸框时，联合模型查找人头和人脸，优先采用可用的头框。主 E6 上的独立人眼模型保留原厂已有的眼框，只提交仍与当前画面匹配的近期结果。

- **侧脸或一只眼被遮挡**时，如果原厂给出一张脸且没有眼点，或扩展找到高置信度脸框，扩展可尝试补一只眼。它会把局部图像水平翻转再定位一次，两个结果的位置一致才提交单眼。
- **背影或只有头框**时，扩展仍要求双眼通过检查才补眼。低置信度的脸框也要通过双眼确认才能提交。取景时可能只显示人物框。

使用 `1.70-r5` 宿主时，将配套的 `Z72APP.BIN` 和 `Z72SLV.BIN` 放在同一张卡的根目录。副 E6 的两个核心按行分担联合模型的卷积计算，使用 ARM 整数双乘加指令 SMLAD。没有适配的副模块时，主 E6 在后台运行联合检测。

从 v0.37.0 开始，头脸联合模型使用 16 通道特征金字塔（FPN），在常规检测没有找到可用候选时，再检查分辨率更高的特征图。人头训练加入了 HollywoodHeads 的 24,000 帧电影画面。人脸和独立人眼模型继续使用对应的脸框和眼点标注。

原厂没有返回脸框、识别图像偏暗时，扩展会提高模型输入的亮度。取景显示、曝光和照片不受影响。宽区域内，扩展可在 384×256 灰度图上沿水平和垂直方向各搜索最多 8 像素，按匹配位置同步移动补检框和眼点。位置校验使用原始灰度，结果超过 180 毫秒或中心移出区域时丢弃。

## 回放对比 / Replay comparison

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

在设定菜单「自定义固件版本」下选择「导出日志」，查看 `[people_af]` 的 `model=portrait_fpn16_hh`。保留原有字段名，`head_runs` 统计联合检测次数，`peer_hits` 统计副 E6 返回的有效候选，`head_frames` 和 `eye_frames` 分别统计实际补交人物框和眼框的帧数。`single_frames` 统计原厂没有眼点时扩展补交单眼的帧数。`slave_dual_runs` 统计双核共同计算次数，`local_runs` 统计主 E6 回退次数。`detect_avg_ms`、`detect_max_ms` 和 `eye_avg_ms`、`eye_max_ms` 分别记录联合检测和人眼定位的平均与最大耗时。人眼耗时包含按需执行的镜像复核。

## English

In the Photo Shooting Menu, open **Enhanced face detection** and choose ON or OFF. It starts ON on first use. The selection is saved to `PEOPLEAF.CFG` on the module card in `Z72EXT` for FAT32 or `EXTENSIONS` for exFAT. [Settings folder](quick-start.md#settings-folder)

In photo AF-S or AF-C, select **Auto-area AF (people)**, **Wide-area AF (L-people)**, or C1/C2 with **Subject detection** set to **People**. In wide-area modes, candidate centers must fall inside the active area. Moving or resizing the area discards results from the old area.

When the camera finds no face, a single model searches for both heads and faces, preferring a usable head box. The separate eye model on the main EXPEED 6 preserves existing stock eyes. With a single stock face lacking eye points or a high-confidence supplemental face, it can add one visible eye after confirming its location in a horizontally flipped crop. Head-only detections still require a pair to add eyes. Low-confidence faces require two eyes for acceptance.

On host `1.70-r5`, place matching `Z72APP.BIN` and `Z72SLV.BIN` files in the root of the same card. Both cores of the second EXPEED 6 share convolution rows using ARM SMLAD instructions. Without a compatible companion, the main processor runs the joint detector in the background.

The 16-channel feature pyramid in v0.37.0 adds a finer detection pass when the coarse pass finds no usable candidate. Head training included 24,000 frames from HollywoodHeads. When the camera returns no face, the extension can brighten a dark input for inference without changing live view, exposure or photographs. In wide-area modes, it checks the original grayscale image for motion up to eight pixels along each axis and shifts the supplemental box and eye points together. Results expire after 180 ms.

On 256 grayscale images with the same recorded stock detections, v0.36.0 and v0.37.0 produced 222 and 227 images with a head or face box. At least one eye was correctly located in 197 and 198 images, and both eyes in 180 and 181. Incorrect eye boxes increased from 14 to 15. Neither version produced boxes on 32 background crops.

When grayscale values were reduced to one quarter and stock results excluded, the number of images with an accepted box rose from 3 to 134. Correct localization of at least one eye rose from 1 to 56. This simulation includes the new input correction and does not reproduce sensor noise or lens defocus.

The [head detector comparison](#困难场景专项回放--difficult-scenes) uses unmodified grayscale inputs without stock results or brightness correction. Hits increased from 52 to 78 of 528 profiles, 13 to 27 of 151 likely rear views and 81 to 113 of 1,200 occluded heads. COCO keypoints provided approximate poses and head locations. Hits in the 8–15 and 16–31 px groups rose from 37 to 39 and 804 to 844. Incorrect boxes also rose from 73 to 83 and 191 to 209. Some samples informed tuning.

On 528 single-eye crops, correct single-eye results increased from 30 to 74 and incorrect ones from 3 to 9. These replay results do not measure lens focus or tracking.

Use **Export log** below **Custom firmware version** in the Setup Menu. The `[people_af]` section identifies the model as `portrait_fpn16_hh`. It reports dual-core participation, local fallback, timings and submitted candidates. `single_frames` counts frames where the extension supplied a single eye when no stock eye was present. Eye timings include mirror confirmation when used.

## 版本更新 / Version history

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
