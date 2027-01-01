# 自动主体识别 / Auto subject detection

从 v0.49.0 起，可在照片或视频中从人物、猫狗、鸟类、车辆和飞机之间自动选择主体类别。每帧由统一模型选类，再由相应的专用模型寻找对焦候选；人物、猫狗和鸟类继续使用各自的头部或眼部识别。

## 开启和使用

1. 在「照片拍摄菜单」或「视频拍摄菜单」中将「自动主体识别」设为 ON。两套开关各自保存，默认都是 OFF。
2. 在相应模式的 i 菜单打开「AF 区域模式」。上排选宽区域 S、L、C1、C2 或自动区域，下排选「自动识别」，按 OK 确认。
3. 需要固定识别对象时，在同一行直接选人物、动物、鸟类、车辆、飞机或外接识别。

关掉菜单开关后，该模式的统一识别立即停用。已存的 C1/C2 区域尺寸和主体选择会保留。重新启用后，可重新选择预设。设置存放在加载卡的 EXTENSIONS 目录，照片开关使用 UNIFPHT.CFG，视频开关使用 UNIFMOV.CFG。

R5 使用两版分类器的分数按类别加权。对鸟类或无主体的判断不明确、飞机得分又接近时，相机会限频调用飞机专用模型。只有专用模型在原有阈值下出框，才改选飞机。

## USB 实机回放

39 张照片以 384×256、384×216 两种尺寸和两种区域回放，共 156 组输入。R5 的同组候选由 42 次增到 46 次。小飞机照片 540 的四组输入都出框。已派工输入的耗时中位数为 97.4 ms。回放覆盖机内推理和候选框。连续追焦、实际写框和镜头合焦需要实景验证。

## English

Auto subject detection in v0.49.0 can select among people, cats and dogs, birds, vehicles, and aircraft. A unified classifier chooses the category, then the existing specialist finds the AF candidate.

1. Turn on **Auto subject detection** in the Photo shooting menu or Video recording menu. The two settings are separate and both default to **Off**.
2. Open **AF-area mode** in the i menu. Choose Wide-area S, L, C1, C2, or Auto-area on the upper row, then select **Auto detection** on the lower row and press OK.
3. To focus on one category, select it directly on the lower row.

Turning the switch off immediately suspends automatic detection in that mode. Saved C1/C2 geometry and subjects are preserved. Select the preset again after enabling detection. The two switches are stored on the loading card under EXTENSIONS in UNIFPHT.CFG and UNIFMOV.CFG.

R5 combines the category scores from two classifiers. For an uncertain bird or background result with a close aircraft score, it can ask the aircraft specialist to confirm the candidate using its existing threshold. Confirmation attempts are rate-limited.

USB camera replay covered 39 photos, or 156 inputs across two frame sizes and two focus areas. R5 increased specialist candidates that matched the photo group from 42 to 46. All four inputs of small-aircraft image 540 produced a candidate. The median time for inputs sent to a specialist was 97.4 ms. Live AF tracking, AF writeback, and lens focus still require a scene test.
