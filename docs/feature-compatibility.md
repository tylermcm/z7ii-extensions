# v0.49.0 功能互斥与连拍限制 / Feature compatibility and burst limits

简体中文 | [English](#english)

选中扩展菜单项后，按机身 `?` 键查看该项的用途和使用条件。部分说明可用多重选择器滚动。

## 照片

| 功能 | 生效条件与切换方法 |
| --- | --- |
| [日期水印](date-stamp.md)、[皮肤柔和](skin-softening.md)、[柔光](soft-glow.md)、[胶片颗粒](film-simulation.md)、[照片 3D LUT](flexible-color.md) | 任一启用时，机身会把普通连拍切到 **S 单张**，自拍保留倒计时且每次只拍一张。需要连拍时，关闭日期水印、皮肤柔和、柔光和胶片颗粒，并在「设定优化校准」退出 3D LUT 的 L 槽。全部停用后，相机在拍摄空闲时恢复原连拍档位和自拍张数。 |
| 日期水印与图片裁切 | 可同时使用。水印按裁切后画幅定位，竖拍按回放方向定位。 |
| 柔光、3D LUT 与胶片颗粒 | 可叠加。先应用柔光，再套 LUT，最后添加颗粒。 |
| 预拍摄与像素变化拍摄 | 两者都要接管快门和拍摄流程。先关闭当前功能，等拍摄、写卡和设置恢复结束，再开启另一项。预拍摄需要 H+，请先关闭上表要求单张的照片效果。 |
| C30／C60／C120 | 在「功能开关」保留「释放模式」和「Open Gate」模块，再在照片拍摄菜单开启「C 连拍」。C 档使用独立的 JPEG 连拍流程。拍摄或录像流程已被占用时，C 档无法开始。要用预拍摄或像素变化拍摄，请先退出 C 档，等写卡完成。 |
| 陷阱对焦与自动拍摄 | 开启自动拍摄时，陷阱对焦暂停。预拍摄或像素变化拍摄占用快门时，也会暂停陷阱对焦。手动操作快门、按 AF-ON 或其他功能接管拍摄时，自动拍摄暂停，回到空闲取景后再检测。 |
| H+ 提速 | 在「H+ 提速」中为实际使用的快门类型开启提速，再选择 H+。机械快门、电子前帘和静音电子快门分别设置。预拍摄或像素变化拍摄接管时，H+ 提速暂停。C 档使用自己的连拍流程。 |
| H+ 提速与主体识别 | 提速时副 E6 优先处理照片。扩展全幅人脸搜索和猫狗识别暂停，独立补眼、鸟类、飞机和车辆识别可由主 E6 继续处理。 |

## 视频

| 功能 | 生效条件与切换方法 |
| --- | --- |
| Open Gate（1372P）与 RAW 视频录制、视频慢门 | Open Gate 分别与两者互斥。要切到 1372P，先停录并关闭 RAW 视频录制和视频慢门。要开启 RAW 视频录制或视频慢门，先停录并切回原厂画面尺寸／帧频。 |
| 提升视频码率与 Open Gate | 可同时用于高画质 1372P 25p、29.97p 和 50p。 |

## English

Highlight a menu item with a `?` icon and press the camera’s `?` button to read its [help](menu-help.md#on-camera-help).

### Photo

| Features | How they work together |
| --- | --- |
| [Date stamp](date-stamp.md#english), [Skin softening](skin-softening.md#english), [Soft glow](soft-glow.md#english), [film grain](film-simulation.md#english), and [photo 3D LUTs](flexible-color.md) | Enabling any of these switches regular continuous release to **S (single frame)**. The self-timer keeps its delay and takes one photo per countdown. To shoot bursts, turn off the four effects and switch out of the 3D LUT L slot in **Set Picture Control**. When all five are inactive and shooting is idle, the camera restores the previous burst mode and self-timer shot count. |
| Date stamp and Image crop | These work together. The stamp follows the cropped frame and the playback orientation. |
| Soft glow, 3D LUTs, and film grain | These can be combined. The camera applies Soft glow first, then the LUT and film grain. |
| Pre-capture and Pixel shift shooting | Both take control of the shutter and capture sequence. Turn off the active feature and wait for shooting, writing, and settings restoration to finish before enabling the other. Pre-capture requires H+, so turn off the effects that require single-frame release first. |
| C30, C60, and C120 | Keep **Release mode** and **Open Gate** enabled in **Feature modules**, then turn on **C-series bursts**. C modes use a separate JPEG capture path and require the photo and movie capture paths to be idle. Exit the C mode and wait for writing to finish before using Pre-capture or Pixel shift shooting. |
| Trap focus and Auto capture | Auto capture pauses Trap focus while Auto capture is on. Pre-capture and Pixel shift shooting also pause Trap focus while they own the shutter. Auto capture pauses when you use the shutter or AF-ON, or when another feature controls capture. It resumes detection once live view is idle. |
| H+ speed boost and subject detection | Enable the boost for the active shutter type and select H+. Pre-capture and Pixel shift shooting suspend this boost. During boosted H+ bursts, the secondary E6 prioritizes photos. The extension pauses full-frame face search and pet detection. Supplementary eye, bird, aircraft, and vehicle detection can continue on the main E6. |

### Video

| Features | How they work together |
| --- | --- |
| Open Gate (1372P), RAW video recording, and slow shutter | Open Gate conflicts with both RAW video recording and slow shutter. Stop recording and turn both off before selecting 1372P. To enable either feature, stop recording and select a stock frame size and rate first. |
| Increase video bitrate and Open Gate | These work together in the High quality 1372P 25p, 29.97p, and 50p formats. |
