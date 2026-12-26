# 增强动物识别 / Enhanced animal detection

[简体中文](#简体中文) · [English](#english)

## 简体中文

v0.44.0 的「照片拍摄菜单 → 增强动物识别」提供关、猫、狗三种选项，默认关闭。使用 `1.70-r5` 宿主，并把配套的 `Z72APP.BIN` 和 `Z72SLV.BIN` 放在同一卡根目录。

模式保存在模块加载卡的 `EXTENSIONS/PETMODE.CFG`，FAT32 使用 `Z72EXT` 目录。从旧版升级后请重新选猫或狗。旧版开关保留在原来的 `PETAF.CFG`，换回旧版时仍可使用。

选择照片 AF-S 或 AF-C，再选择「自动区域 AF（动物）」「宽区域 AF（L－动物）」，或将 C1／C2 的「主体识别」设为「动物」。原厂候选优先。空缺时，副 E6 运行 Gen3 串联模型，依次检查全身、猫或狗的头部，以及眼睛。主 E6 在 180 ms 内两次补检的位置和尺寸一致时确认候选，再核对当前画面并提交。 [PR #48](https://github.com/JKWTCN/z7ii-extensions/pull/48)

### v0.44.0 实机记录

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

In v0.44.0, **Photo Shooting Menu → Enhanced animal detection** offers Off, Cat, and Dog. It defaults to Off. Use host `1.70-r5` with matching `Z72APP.BIN` and `Z72SLV.BIN` files on the same card. The module saves the mode to `EXTENSIONS/PETMODE.CFG` or `Z72EXT/PETMODE.CFG` on FAT32. After upgrading, select Cat or Dog again. The previous switch stays in `PETAF.CFG` for use with the older module.

Use photo AF-S or AF-C with **Auto-area AF (animals)**, **Wide-area AF (L-animals)**, or C1/C2 with **Subject detection** set to **Animals**. Nikon's candidates take priority. When the list is empty, the second EXPEED 6 runs the Gen3 cascade to look for a body, a cat or dog head, and eyes. The main processor confirms two supplementary detections with similar positions and sizes within 180 ms, checks the current image, and then submits the candidate. [PR #48](https://github.com/JKWTCN/z7ii-extensions/pull/48)

### v0.44.0 camera results

The cat model completed 88 companion inferences, averaging 34.0 ms, with no valid head boxes. The dog model completed 48, averaging 34.8 ms, with two valid head boxes. Neither mode produced a confirmed candidate or a companion timeout in this sample. See the [model notes](../tools/pet_af/README.md) for training data.

Camera logs recorded three Cat submissions and nine Dog submissions to Nikon AF. The Dog model passed its eye-lock check five times, while the Cat model ran the eye stage without reaching the threshold. The eye check places the head-box center between the two eyes. These logs do not identify individual eye-lock submissions or verify focus on an eye. They also do not distinguish the exact R14 and R14b builds, so the edge-box and small-target changes still need specific verification. Use **Setup Menu → Export log** to read `[pet_af]`.

### v0.42.0 results

On the 747 Oxford-IIIT Pet validation images with head annotations, the earlier PR replay and the camera ARM implementation matched every Q9 score and every accepted box at the −616 threshold. They accepted 251 frames and localized 151 head boxes at IoU ≥ 0.5, for 20.21% recall. Recall was 26.75% for cats, 17.34% for dogs, and 0.00% for heads whose long side was 16 to under 64 pixels. [PR results](https://github.com/JKWTCN/z7ii-extensions/blob/6070254205f48f8d97e5172b027ec75cd0886025/tools/pet_af/RESULTS.md)

On a Z 7 II, the first build averaged 43.22 ms over 216 main-processor runs. The second processor averaged 15.32 ms for inference and 28.45 ms round trip over 295 completed requests. Those requests returned zero head candidates. On-camera focusing benefits remain unverified. **Export log** records separate inference and round-trip timings in microseconds and includes candidate validation, confirmation, and submission counts in `[pet_af]`.
