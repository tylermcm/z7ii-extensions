# 追焦优化 / AF-C tracking optimization

## 中文

从 v0.48.0 起，在 **照片拍摄菜单 → 追焦优化** 中选择 **ON** 或 **OFF**。首次使用默认 **OFF**。关闭后，鸟类和飞机识别仍可使用。

![Z 7II 照片拍摄菜单，追焦优化已开启](images/afc-tracking/menu.png)

1. 在照片模式选择 **AF-C**。
2. 在 **i 菜单 → AF 区域模式** 中选择自动区域或宽区域，主体选**鸟类**或**飞机**。
3. 半按快门或按住 **AF-ON** 跟拍。无需按 J 键启动主体跟踪。

**连续跟踪。** 两次识别之间，原厂跟踪器会根据当前画面更新目标位置。如果同一次识别的旧坐标可能把对焦框拉回去，且原厂仍可靠地跟住同一目标，扩展会让原厂继续跟踪。新的识别结果仍会交给相机关联。

**找回鸟头。** 使用自动区域 AF（鸟类）时，如果原厂和扩展都暂时没有找到目标，扩展会在最近识别到的鸟头附近再次核对当前画面。匹配通过后，才把位置交给相机。宽区域继续在所选区域内搜索。长时间遮挡、目标快速移出搜索范围或多只鸟交叉时，仍可能丢失或切换目标。

此开关只影响照片 AF-C 的鸟类和飞机识别。人脸和动物增强继续使用各自的开关。设置保存在加载模块的卡上，文件为 `EXTENSIONS/AFTRACK.CFG`，使用短目录名时为 `Z72EXT/AFTRACK.CFG`。

## English

Starting with v0.48.0, select **Photo Shooting Menu → AF-C tracking optimization → ON**. The default is **OFF**. Bird and aircraft detection remain available when the option is off.

1. Select **AF-C** in photo mode.
2. In the **i menu → AF-area mode**, select Auto-area AF or Wide-area AF and choose **Birds** or **Aircraft**.
3. Half-press the shutter-release button or hold **AF-ON** to track the subject. You can leave J-button subject tracking inactive.

**Between detections.** The camera updates the subject position using the current frame. When reusing an older detection could pull the focus box back, the extension lets the camera keep tracking if it still has a reliable match for the same subject. Fresh detections continue to reach the camera.

**Bird head recovery.** In Auto-area AF (birds), if both tracking and detection lose the subject, the extension checks the current frame near the last detected head. It submits a position only after a successful match. Wide-area AF keeps its existing search area. Long occlusions, rapid movement or birds crossing paths can still cause tracking to stop or switch targets.

This option applies only to birds and aircraft in photo AF-C. Enhanced face and animal detection have separate switches. The module card stores the setting in `EXTENSIONS/AFTRACK.CFG` or `Z72EXT/AFTRACK.CFG` when short directory names are required.
