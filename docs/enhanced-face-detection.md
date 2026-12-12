# 增强人脸识别 / Enhanced face detection

在照片拍摄菜单底部选择「增强人脸识别」，使用原厂 ON/OFF 子菜单。首次使用时为 ON。保存后的选择随加载卡保留，配置文件名为 `PEOPLEAF.CFG`。FAT32 卡使用 `Z72EXT`，exFAT 卡使用 `EXTENSIONS`。 [配置目录](quick-start.md#配置目录)

在照片模式选择 AF-S 或 AF-C，使用「自动区域 AF（人物）」「宽区域 AF（L－人物）」，或将 C1／C2 的「主体识别」设为「人物」。原厂识别完成后，扩展从有效取景帧异步补检。原厂没给出脸框时，人头模型可提供人物框，再从头框定位眼睛。原厂只给出一个人脸候选且缺眼时，主 E6 尝试补眼。已有的原厂眼框保留。模块只提交仍与当前画面匹配的候选。宽区域补检使用当前对焦框，移动或调整对焦框后丢弃旧区域的结果。

`1.70-r5` 配对模块可把人头模型交给副 E6。缺少适配的副模块时由主 E6 后台运行。人头卷积使用 ARM 整数双乘加指令 SMLAD。

| 同一批 256 张的 USB 灰度图回放 | 原厂 | 人头和眼睛补检 |
| --- | ---: | ---: |
| 出人脸框或人头框 | 205 | 221 |
| 至少一个眼框 | 199 | 200 |
| 出两个眼框 | 180 | 191 |
| 至少一只眼定位正确 | 194 | 197 |
| 双眼都定位正确 | 171 | 180 |
| 定位错误的眼框 | 14 | 14 |

人头备选框按出框计数。原厂无脸框的 51 张中，16 张有头框，1 张找对双眼。32 张背景裁块均无出框。数字来自 USB 回放，实时取景的出框和合焦表现需要在机身上另行验收。

排查时可在设定菜单「自定义固件版本」下「导出日志」查看 `[people_af]`。其中 `head_runs` 为人头推理次数，`peer_hits` 为副 E6 返回有效人头框的次数，`head_frames` 和 `eye_frames` 分别为实际补交候选框和眼框的帧数。

## English

In the Photo Shooting Menu, open **Enhanced face detection** and choose ON or OFF. It starts ON on first use. The selection is saved to `PEOPLEAF.CFG` on the module card in `Z72EXT` for FAT32 or `EXTENSIONS` for exFAT. [Settings folder](quick-start.md#settings-folder)

In photo AF-S or AF-C, select **Auto-area AF (people)**, **Wide-area AF (L-people)**, or C1/C2 with **Subject detection** set to **People**. After stock recognition, the extension can propose a head where no face was found and search it for eyes. With a single stock face candidate, it can add a missing eye while keeping stock eye results. It submits only recent candidates whose image patch still matches the current frame. In wide-area modes, supplemental candidates are limited to the active focus area. Moving or resizing the area discards results from the old area.

Matching modules on `1.70-r5` can run the head detector on the second EXPEED 6. With no compatible companion, the main processor runs the detector in a background task. Head convolutions use ARM's integer SMLAD instruction.

On 256 USB-replayed frames, face or head boxes increased from 205 to 221, and frames with both eyes located correctly increased from 171 to 180. Incorrect eye boxes stayed at 14. The 51 frames without a stock face box yielded 16 head proposals and one correct eye pair. All 32 background crops remained clear. Live-view AF and focus performance require separate camera acceptance testing.

The Setup Menu's **Export log** entry below **Custom firmware version** includes a `[people_af]` section with inference, companion hit and supplemental candidate counts.
