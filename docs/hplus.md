# 电子快门 H+ 提速 / Electronic shutter H+ boost

## 中文

从 v0.48.0 起，Z 7II 可在静音拍摄时提高 H+ 连拍速度。开关默认关闭。

1. 在**照片拍摄菜单**中开启**静音拍摄**和**电子快门 H+ 提速**。
2. 选择 **H+** 释放模式、**FX** 影像区域和**大尺寸**。画质选择 **RAW** 或 **RAW + JPEG**，NEF 可用 12 位或 14 位。
3. 按住机身快门连拍，松开结束。选择 **OFF** 可恢复原厂连拍时序。开关不会替你改变画质、释放模式或快门速度。

### 速度与限制

下表是 Z 7II 机身快门实拍结果。两次拍摄均使用 RAW + JPEG Fine、1/50 秒、f/4、ISO 400 和 AF-C 单点。旧版在此画质下未触发提速，作为参考。按首末照片的拍摄时间差计算平均帧率，NEF 和 JPEG 合计为一次曝光。

| NEF 位深 | 旧版参考 | 开启提速 | 本次张数 | 第 8 张至末张 |
| --- | ---: | ---: | ---: | ---: |
| 12 位 | 7.06 fps | 10.67 fps | 44 | 10.78 fps |
| 14 位 | 5.86 fps | 8.87 fps | 38 | 8.90 fps |

扩展没有前 8 张的限制。实际速度和连续张数取决于曝光、对焦、机身连拍上限、缓冲和写卡速度。宽区域 L 或自动区域开启主体识别时，包括使用这些区域的扩展模式，只缩短拍摄请求间隔，保留原厂传感器和图像传输时序，提速幅度可能很小。仅 JPEG、机械快门和视频不适用。

设置保存在加载模块的卡上，文件为 `EXTENSIONS/HPLUS.CFG`，使用短目录名时为 `Z72EXT/HPLUS.CFG`。如出现画面局部异常或拍后取景未恢复，请停止拍摄，等写卡灯熄灭后关机重启，关闭提速并保留相关照片。

## English

Starting with v0.48.0, the Z 7II can shoot faster bursts in H+ during silent photography. The boost is off by default.

1. In the **Photo Shooting Menu**, turn on **Silent photography** and **Electronic shutter H+ boost**.
2. Select **H+**, the **FX** image area and **Large** image size. Choose **RAW** or **RAW + JPEG** with 12-bit or 14-bit NEF recording.
3. Hold the camera's shutter-release button to shoot a burst. Release it to stop. Select **OFF** to restore stock timing. The switch leaves image quality, release mode and shutter speed unchanged.

### Speed and limitations

These Z 7II bursts used the camera's shutter-release button, RAW + JPEG Fine, 1/50 s, f/4, ISO 400 and single-point AF-C. The earlier build did not apply the boost at this image quality. The averages use the time between the first and last exposures, counting each NEF and JPEG pair once.

| NEF depth | Earlier build | Boost on | Shots with boost | Shot 8 to last |
| --- | ---: | ---: | ---: | ---: |
| 12-bit | 7.06 fps | 10.67 fps | 44 | 10.78 fps |
| 14-bit | 5.86 fps | 8.87 fps | 38 | 8.90 fps |

The boost can continue beyond eight shots. Exposure, focus, the camera's burst limit, buffer capacity and card write speed affect burst speed and length. With subject detection in Wide-area AF (L), Auto-area AF or extensions based on these modes, only the interval between capture requests changes. The camera retains stock sensor and image transfer timing, so gains may be small. JPEG-only shooting, the mechanical shutter and video are unaffected.

The setting is stored on the card that loaded the module in `EXTENSIONS/HPLUS.CFG` or `Z72EXT/HPLUS.CFG` on cards using short directory names. If part of an image looks corrupted or live view fails to return, stop shooting. Wait for the card access lamp to go out, restart the camera, turn the boost off and keep the affected photos.
