# Open Gate 视频

Open Gate 在 Nikon Z 7II C 1.70 的 FX 视频模式下提供 **2058 × 1372、25p、3:2** 的机内录像。原厂菜单和取景画面以 **OG 25** 标识这个档位。

## 选择 OG 25

1. 切换到视频模式。在「视频拍摄菜单 → 选择影像区域」选 **FX**，将「视频文件类型」设为 **MP4**。
2. 关闭扩展里的 RAW 视频和视频慢门。这两项功能与 Open Gate 共用视频处理资源，切换前先退出当前录像。
3. 打开「视频拍摄菜单 → 画面尺寸／帧频」，选 **2058×1372；25p**。该项在原厂 1920×1080；25p 的下一行。按 **OK** 确认，返回取景。

![视频拍摄菜单的画面尺寸／帧频显示 OG 25](images/movie-open-gate/video-menu.jpg)

![画面尺寸／帧频列表中的 OG 25（2058×1372，25p）](images/movie-open-gate/frame-size.jpg)

也可在 i 菜单高亮「画面尺寸／帧频」，用指令拨盘切到 **OG 25** 后按 **OK**。进入 i 子页时，在最后一组的 **1080×5 24** 往右一格选中 **OG 25**，再按 **OK**。确认后检查取景右上角是否显示 **OG 25**。

## 取景与录制

在后屏看到 **OG 25** 后，用机身录像键开始或停止录制。停录后可以在电脑播放器里查看实际输出的画面尺寸和帧率。

退出 i 菜单或主菜单后会恢复 **OG 25** 取景。将「电子减震」从开启切到关闭后，仍可使用 **OG 25** 录制。要退出 Open Gate，在「画面尺寸／帧频」中选择原厂档位。

![待机取景右上角显示 OG 25](images/movie-open-gate/live-view.jpg)

![录制中同时显示 REC、红框与 OG 25](images/movie-open-gate/recording.jpg)

## English

Open Gate adds in-camera **2058 × 1372 at 25p** with a **3:2** aspect ratio on the Nikon Z 7II C 1.70. The camera identifies the mode as **OG 25**.

1. Enter movie mode and select **FX** and **MP4** in the Movie Shooting Menu.
2. Stop any recording and turn off the RAW video and extended shutter speed extensions before switching to Open Gate. They share movie processing resources.
3. In **Movie Shooting Menu → Frame size/frame rate**, choose **2058×1372; 25p**, directly below the stock **1920×1080; 25p** option. Press **OK** and return to live view.

For quick access, highlight **Frame size and rate/Image quality** in the **i** menu. Turn the command dial to **OG 25** and press **OK**, or open the settings page, move right once from **1080×5 24** on the last frame-rate page, and press **OK** on **OG 25**.

**OG 25** live view resumes after you leave the **i** menu or the main menu. Turning off **Electronic VR** preserves **OG 25** recording.

Once **OG 25** appears in rear-screen live view, use the movie-record button as usual. Select a stock frame size and rate to return to standard movie recording.

## 版本更新 / Version history

### v0.33.1

- 修复先启用波形图时，Open Gate 无法重读异常编码元数据的问题。两项功能现在使用独立的跳板。已在 Z 7II 实机验证两种启用顺序。[曝光图表](histogram-horizon.md#v0331)
- Fixed a conflict that could prevent Open Gate from retrying invalid encoder metadata reads when Waveform was enabled first. The two hooks now use separate branch islands. Both activation orders were verified on a Z 7II. [Exposure graph](histogram-horizon.md#v0331)

### v0.33.0

- 保留 FX 3:2 读出，MP4 直接输出 ISP 的 2058 × 1372、25p 有效画面，去除右侧 12 列和底部 8 行补边。
- 修复录制时取景和原片下方的横向色带，以及 H.264 输出异常导致的停录。Z 7 II 使用 C 1.70-r5 连续录制 36.72 秒，918 帧均可解码。
- 修复复制慢动作档位的原厂菜单事件表时遗漏结束标记的问题。
- Open Gate keeps the FX 3:2 readout and records the full 2058 × 1372 active ISP image at 25p, removing the 12 padded columns on the right and 8 padded rows at the bottom.
- Fixed horizontal banding during recording in live view and recorded footage, and a recording stop caused by invalid H.264 output metadata. A Z 7 II running C 1.70-r5 recorded 36.72 seconds, and all 918 frames decoded.
- Fixed missing menu event terminators when copying the stock slow-motion presets.

### v0.31.0

- 修复进出 i 菜单或主菜单时退回 1080/25 的问题。电子减震由开启切到关闭后仍可录制 2070 × 1380、25p。已通过 Z 7II 实机验证。
- Fixed Open Gate falling back to 1080/25 when opening or leaving the i menu or main menu. Turning off Electronic VR preserves 2070 × 1380 at 25p recording. Verified on a Z 7II.

### v0.30.0

- 修复通过 i 菜单和指令拨盘选择 Open Gate 时的确认和刷新，以及与风味灵活颜色共用回调的问题。
- Fixed confirmation and refresh when selecting Open Gate with the i menu or command dial, including a callback conflict with Flexible Color.

### v0.29.0

- 新增 FX 下 2070 × 1380、25p、3:2 机内录像，可从原厂「画面尺寸／帧频」菜单选择 **OG 25**。该版本的 i 菜单和指令拨盘选择存在已知问题。
- Added in-camera 2070 × 1380, 25p, 3:2 recording in FX mode as **OG 25** in the stock Frame size/frame rate menu. This release had known issues with i-menu and command-dial selection.
