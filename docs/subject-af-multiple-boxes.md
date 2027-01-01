# 多主体识别框与宽区域主体切换

<a id="movie-af"></a>
## 视频取景与录制 / Movie standby and recording · v0.46.0

在自动区域、宽区域 L 或视频 C1／C2 中启用人物或动物识别。检测到多个主体时，灰框标出其他候选。识别出双眼时，同一主体可同时显示两个眼框。待机和录制中都可以使用这些识别框。

「视频拍摄菜单 → 宽区域主体切换」默认关闭，方向键移动对焦区域。开启后，使用方向键或[视频 g2](g2-custom-controls.md) 分配的方向键切换区内主体，外框留在原位。照片和视频的开关分别保存。

| 宽区域 L · Wide-area L | 自动区域 · Auto-area |
| --- | --- |
| ![2160p 30 待机，红色区域外框内显示眼框和灰色候选框](images/movie-af/wide-l-2160p.png) | ![2160p 30 待机，自动区域显示人物候选框和眼框](images/movie-af/auto-area-2160p.png) |

With people or animal detection enabled, Auto-area, Wide-area L and movie C1/C2 can show multiple subjects and both eyes in standby and during recording. **Movie Shooting Menu → Wide-area subject switching** defaults to **OFF**. Turn it on to select another subject inside the area with the multi-selector or [g2 direction assignments](g2-custom-controls.md#english). The screenshots above show movie standby.

## 照片取景

v0.43.0 在 Z 7 II 照片取景中显示多个主体识别框。使用 `1.70-r5.1` 或 `1.70-r5` 宿主。支持自动区域 AF、宽区域 AF（L-人物／动物），以及主体识别设为人物或动物的 C1／C2。宽区域只显示当前对焦区域内的候选。

当前主体的框沿用相机 AF 状态的颜色，其他候选使用灰框。检测到眼睛时优先画眼框，同一主体的两只眼可同时显示。AF-S 合焦后，实际合焦的眼框变绿。自动区域沿用原厂方向键选择，左右箭头提示相应方向还有候选主体。

## 宽区域主体切换

在「照片拍摄菜单 → 宽区域主体切换」中选择 **ON** 或 **OFF**。

- **OFF**（默认）时，方向键移动对焦区域。
- **ON** 时，方向键选择该方向上的区内候选，对焦区域留在原位。该方向没有有效候选时保留当前主体。

在「自定义设定菜单 → f2 自定义控制 → 按下」中，可将 Fn1 等按键分配为「方向键（上／下／左／右）」。这些按键跟随同一个开关。方向键已有其他 f2 分配时，按原分配执行。开关及上述方向分配保存到加载卡的 `EXTENSIONS/WIDESEL.CFG`，FAT32 卡使用 `Z72EXT/WIDESEL.CFG`。 [照片 f2 按钮自定义](f2-custom-controls.md)

## 实机截图

2026-12-24，R7 通过 Z 7 II 实机验证。以下画面均来自相机的屏幕截图功能。 [屏幕截图](screen-capture.md)

![照片拍摄菜单选中宽区域主体切换，右侧显示 OFF](images/subject-af-multiple-boxes/wide-area-switch-off.png)

| 宽区域 L／Wide-area L | 自动区域／Auto-area |
| --- | --- |
| ![宽区域轮廓内同时显示两只眼框和另一个主体框](images/subject-af-multiple-boxes/wide-area-candidates.png) | ![自动区域取景同时显示双眼框和另一候选主体框](images/subject-af-multiple-boxes/auto-area-candidates.png) |

## English

v0.43.0 displays multiple subject detection boxes in photo live view on the Z 7 II with `1.70-r5.1` or `1.70-r5` host firmware. It supports Auto-area AF, Wide-area AF (L) with People or Animals, and C1/C2 with either of those subject detection settings. Wide-area AF shows candidates within the active focus area.

The current subject uses the camera's AF status colors and other candidates appear in gray. Eye boxes take priority over larger subject boxes, and both eyes can appear together. In AF-S, the focused eye turns green when focus is confirmed. Auto-area AF retains Nikon's directional selection and shows arrows when candidates are available on either side.

**Photo Shooting Menu → Wide-area subject switching** defaults to **OFF**, so directions move the focus area. Choose **ON** to select a candidate in the pressed direction while keeping the area in place. If no candidate is available in that direction, the current subject stays selected.

Under **Custom Settings Menu → f2 Custom controls → Press**, assign **Direction key (up/down/left/right)** to a button such as Fn1. These assignments follow the same switch. Any other f2 assignment to a physical direction key still takes priority. The switch and direction assignments are saved as `WIDESEL.CFG` under `EXTENSIONS/` on the module card, or `Z72EXT/` on FAT32. [Photo f2 Custom controls](f2-custom-controls.md#english) · [On-camera screenshots](#实机截图)

## 原厂调用链和开发记录

照片主体 AF 的原厂候选表和取景绘制器都支持多个条目。可由卡载模块读取原厂候选，在取景叠加层补画灰框，继续使用原厂当前目标、合焦反馈和方向键选择。以下证据来自主核固件静态分析及合成输入回放，LCD、EVF 与实际识别结果仍需实机验证。

### 原厂调用链

| 环节 | 已核对的行为 |
| --- | --- |
| 可切换目标 | `0x10237454` 生成供自动区域切换使用的有序记录。`0x10237794` 和 `0x10237A76` 将结果复制到控制对象 `+0x12C0`。`0x10230548` 以首项为当前基准，按方向遍历其余步长为 `0x40` 的记录，并检查状态。`0x102307D2 → 0x1035DFE0` 交付两个方向的可用标志。 |
| 识别类型 | `0x10236F88` 按选中主体的部位状态读取主体矩形、眼 A 或眼 B，并走原厂坐标换算。`0x102370D2` 还检查眼尺寸门槛和有效性。现有材料确认这条路径有主体与眼框字段，各识别模式是否额外提供独立头框和身体框待核实。 |
| 显示快照 | `0x10236DDA → 0x1035DD52` 保存带源时间的显示结果。`0x1035A3EE → 0x10359176` 为取景生成候选矩形；后者可以复制多个矩形，也有仅复制当前目标并清除方向标志的分支。快照通过 `0x04380001` 交付 GUI。 |
| 取景绘制 | `0x1057F990` 把快照 `+0x348` 的矩形数量交给绘制请求。绘制类型 7 的上限为 42，类型 8、9 的上限为 1。`0x1057F4E0` 换算坐标，`0x106B852A → 0x106DCD6C` 生成每个 12 字节的绘制条目。原厂为同一批条目使用同一个颜色状态，条目自身有独立的调色板索引。 |

核对镜像 SHA-256 为 `478caf02dba41fa9144c0c4b6e1a051dc556d40e51a79a308bdd1169efb9dbbe`。在 Unicorn 中执行上述路径的原厂指令，外围锁、复制及属性读取按用例提供固定返回值。

- 同一份三矩形输入，常规分支输出三个框，选中分支输出所给的一个选中框并清除方向标志。输入的候选数量仍为三。
- 绘制类型 7 接受三个框并为各框生成坐标和颜色索引，类型 8、9 将三个框截成一个。
- 以横坐标 100 的主体为当前目标，原厂方向查找分别选中 60 和 118，跳过状态无效的 102。只保留当前主体且没有备用眼时，两侧均无可切换目标。给当前主体提供一个可切换的备用眼后，原厂方向查找也会返回成功，但返回的仍是同一个主体 ID。

## 卡载实现的约束

- 灰框来自同帧有效的原厂候选，先按主体记录归并，再优先用有效眼框，依次回退到同一主体可用的头框或身体框。两只眼都可用时，当前主体沿用原厂所选眼睛。部分识别模式的候选是否包含眼点，要通过实机记录核对。
- 当前主体使用原厂的选中框和合焦状态。着色须支持选中框黄色、AF-S 确认合焦后绿色、其余候选灰色。多框与 AF-C 绿色反馈共存时，需要保留发布基线已有的反馈行为。
- 左右箭头由相应方向可切换的其他主体决定，需比较主体 ID。原厂在部分状态会优先切换同一主体的眼睛，需核对箭头出现时按键实际选中的主体。取景绘制增加候选框前，需要核对显示快照与候选表的帧或时间关联，以及宽区域与放大取景的坐标裁切。
- [主体 AF SDK](../extensions/sdk/core/subject_af.c) 已持有识别框显示订阅，部分鸟类构建还占用 `0x106B852A`。接入同一位置时使用现有安装者。现有[合焦反馈](../extensions/plugins/afc_feedback/feedback.c)在原厂绘制请求阶段接入。

## v0.42.0 实机测试 R2

[卡载实现](../extensions/plugins/subject_boxes/display.c)复用原厂 AF 已计算的主体矩形，按同一记录中两只眼的位置和尺寸换算眼框。AF 发布回调只处理这批结果，模式和时间从取景任务读取。LCD／EVF 使用同一输入帧的候选生成独立绘制请求，沿用原厂矩形与箭头分支。候选缺失、过期或无法匹配原厂选中框时回退到原厂绘制。

同一主体有两只有效眼时画两个眼框。当前主体的可用眼框显示黄色，合焦后只给原厂当前眼加绿色。其他主体的有效眼框用灰色。没有有效眼时沿用当前可用主体框。左右箭头按其他主体的位置生成，忽略当前主体的第二只眼。

R1 的实机反馈包括多人场景卡死。收到的导出文件中 `[exception]` 的 `master`、`slave` 均为 `none`，`[subject_boxes]` 的活动计数为零，无法定位该次卡死。R2 移除了 AF 发布回调中额外的属性读取和原厂投影调用，并将取景快照移出任务栈。诊断新增候选发布入口和绘制完成计数。

ARM 回放覆盖原厂主体框调用点、双眼、重复记录合并、主体框回退、LCD／EVF 的灰黄绿矩形、方向切换和过期回退。回放执行原厂显示转换、矩形生成及两个颜色转换入口。机身帧匹配、眼坐标和卡死是否消失需要复测。测试包从 v0.42.0 发布源码构建，沿用同版辅助核与资源文件。

## v0.42.0 实机测试 R3

复测确认 R2 已安装，发布入口进入 59 次，候选发布及扩展绘制均为零。原厂选中目标的状态 4 在 `0x10236B92 → 0x10236D1E` 跳过状态 3 的多候选坐标转换循环。R3 直接读取 AF 控制对象 `+0x12C0` 的有序记录、所选主体记录 `0xB26B29F8` 和 `+0x630` 的源候选。它在同帧、原厂选中矩形相符时将备用眼框及其他主体追加到本次取景矩形列表。首轮复测覆盖横向照片自动区域 AF 的后屏和 EVF，取景箭头按其他主体的位置显示，方向键走原厂选择路径。

R3 通过 AF 发布和取景矩形裁切两个运行时接入点工作。它沿用原厂矩形画法，在当前原厂调色板中选接近中灰的颜色作为候选色。ARM 回放从状态 4 的零输出候选输入读取到三个主体和两对眼点，验证选中主体的第二个黄框、合焦绿框、两侧箭头及过期回退。模拟输入中的双眼字段有值。实际场景是否提供两只有效眼点，以及卡死是否消失，仍需上机核对。

## v0.42.0 实机测试 R4

R3 实机日志中，362 帧发布了有效主体，其中 207 帧为双眼，375 次进入绘制检查，匹配为零。选中框走的是状态 3 的路径。`0x10236D18` 将选中矩形写入控制对象 `+0x56`，即显示结果 `+0x42`，再由 `0x10359314` 复制到取景快照。R4 同时匹配这条路径和状态 4 的 `+0x2CA`。原厂选用相邻帧的 AF 报告时，R4 要求矩形完全相同、模式一致且记录在 70 毫秒内。遇到主体身份歧义时沿用原厂显示。

随 R3 日志导出的主核异常记录时间为当地 21:01:01，早于 R3 构建。记录为 Data Abort，`PC=0x10360F78` 执行按字批量写入指令，`DFAR=0xB358D5DA` 只有半字对齐。前版将多个矩形写入步长为 10 字节的请求表时使用了需要字对齐的复制函数。R3 和 R4 改用原厂 12 字节绘制条目。R4 的 ARM 回放执行了真实复制例程，并检查其源和目标的字对齐。
