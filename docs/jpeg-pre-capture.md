# Pre-capture / 预拍摄

In photo mode on the Nikon Z 7II C 1.70, scroll past **Silent photography** at the bottom of the Photo Shooting Menu and open **Pre-capture** to enable it and choose the duration, start control and file type. After you enable pre-capture and return to photo live view, the camera switches to silent photography and **Continuous H (extended)**. Turning it off restores the previous settings after the current burst and writes have finished.

在 Nikon Z 7II C 1.70 的照片模式下，在照片拍摄菜单底部的「静音拍摄」之后打开「预拍摄」并开启，选择时长、启动方式和文件类型。开启后回到照片取景时，相机会临时切换至静音拍摄和**高速连拍（延长，H+）**，关闭后会等本轮连拍和写卡结束，再恢复原来的设置。

| Setting / 设置                     | Options / 选项                                                        | Default / 默认            |
| ---------------------------------- | --------------------------------------------------------------------- | ------------------------- |
| Pre-capture switch / 预拍摄开关    | On, Off / 开启、关闭                                                  | Off / 关闭                |
| Pre-capture time / 预拍摄时间      | 0.3 s, 0.5 s, 0.7 s, 1.0 s                                            | 1.0 s                     |
| Start pre-capture / 预拍摄启动方式 | Half-press, AF-ON, or either / 仅半按快门、仅 AF-ON、半按快门或 AF-ON | Either / 半按快门或 AF-ON |
| Pre-capture type / 预拍摄类型     | RAW+JPEG, JPEG, RAW                                                  | JPEG                      |

In the value column, `1s` corresponds to the `1.0 s` choice, and `RAW+J` means RAW+JPEG. For help, highlight **Pre-capture** in the Photo Shooting Menu and press `?`. [Menu help and values](menu-help.md#english)

右侧的 `1s` 对应选择页的 `1.0 s`，`RAW+J` 表示 RAW＋JPEG。在照片拍摄菜单选中「预拍摄」并按 `?` 可打开机内帮助。 [菜单帮助与数值显示](menu-help.md)

Hold the selected control to start H+. Fully pressing the shutter keeps the same burst running and marks the point for saving buffered frames. Release the shutter and let pending writes finish. The chosen pre-capture type applies to the entire session. The camera's card role controls placement, including backup or saving RAW and JPEG to separate cards.

按住选定按键启动 H+，全按快门后继续同一次连拍，并以全按为界保留已缓存的照片。松开后等待写卡完成。选定的类型应用于整轮，文件按机身的卡槽设置保存，包括双卡备份或 RAW／JPEG 分卡。

**Start pre-capture** selects which button starts buffering. Custom Setting a6 **AF activation** controls how autofocus starts. With **Shutter/AF-ON**, half-pressing the shutter starts autofocus. With **AF-ON only**, use AF-ON to focus.

「预拍摄启动方式」决定哪个按键开始缓存。自动对焦由自定义设定 a6「触发 AF」控制。选「快门/AF-ON 按钮」时，半按快门会启动对焦。选「仅 AF-ON 按钮」时，用 AF-ON 对焦。

The module saves the switch, duration, start control, and file type in `EXTENSIONS/PREDEV.CFG` on the module card for regular modes. Starting with v0.35.0, these settings can also follow U1, U2, and U3. [U-mode extension settings](user-settings.md#english) AF-ON RAW+JPEG tests saved exposures taken before full press. The number of retained exposures varies with available memory and the timing of the native pipeline.

普通档的开关、时长、启动方式和类型保存在加载卡的 `EXTENSIONS/PREDEV.CFG`。从 v0.35.0 起，这些设置也可随 U1、U2 和 U3 恢复。 [U 档扩展设置](user-settings.md)独立模块实测确认 AF-ON 可保存全按前拍到的 RAW＋JPEG，能保留的张数随可用内存和原厂流水线时序变化。

The number of frames retained depends on available buffer space, file size, and the memory card's write speed. During a long burst, a full write queue can cause dropped frames and gaps in file numbering. With **Image review** enabled, the camera can automatically review photos after a full press. Releasing the pre-capture control without fully pressing the shutter returns to live view. You can also use the playback button once writing finishes.

实际保留张数取决于可用缓存、文件大小和存储卡写入速度。长时间连拍时，待写队列满载可能出现掉帧和编号空档。开启「图像查看」后，全按拍摄可自动回看。仅启动预拍摄后松手会回到取景。写卡完成后，也可用机身播放按钮查看保存的照片。

## Hardware example / 实拍示例

This sequence saved 77 JPEGs. The red outline marks the four pre-capture frames **DSC_7269.JPG**, **DSC_7271.JPG**, **DSC_7272.JPG**, and **DSC_7273.JPG**. **DSC_7274.JPG** is the first of 73 frames captured after fully pressing the shutter.

这组实拍共保存 77 张 JPEG。红框里的 4 张是**预拍照片**，分别是 **DSC_7269.JPG**、**DSC_7271.JPG**、**DSC_7272.JPG** 和 **DSC_7273.JPG**。全按快门后连拍了 73 张，第一张是 **DSC_7274.JPG**。

![JPEG pre-capture sequence with a millisecond clock / JPEG 预拍摄实拍序列及画面毫秒时间](images/z7ii-jpeg-pre-capture-sequence.png)

## 版本更新 / Version history

### v0.39.2

- 新增 RAW 类型。选中后，预拍帧和全按续拍帧均只保存为 `.NEF`。已通过 Z 7II 实机验证。
- Added the RAW option. Buffered frames and the burst after a full press are saved as `.NEF` files only. Verified on a Z 7II.

### v0.36.0

- 修复 a6「触发 AF」设为「快门/AF-ON 按钮」时，半按启动预拍却未触发对焦的问题。已通过 Z 7 II 实机验证。
- Fixed loss of autofocus when starting pre-capture with a shutter half-press and a6 set to **Shutter/AF-ON**. Verified on a Z 7 II.

### v0.28.1

- 确认开启或关闭后，预拍摄菜单右侧立即显示 ON 或 OFF。已通过实机验证。
- The pre-capture menu shows ON or OFF immediately after confirmation. Verified on camera.

### v0.1.0-preview.54

- 新增 RAW＋JPEG 类型，支持成对保存和机身双卡设置。
- Added RAW+JPEG pairing and support for the body’s card roles.

### v0.1.0-preview.42

- 开启 FTP 自动发送后，预拍帧和全按后的连拍照片可在写卡完成时加入发送队列。
- With FTP auto send enabled, pre-captured frames and subsequent burst photos can enter the upload queue after saving.

### v0.1.0-preview.19

- 预拍窗口与全按后的 H+ 连拍使用原厂 JPEG 写卡队列。全按后按「图像查看」设置自动回看，仅预拍后松手则返回取景。同版后续发布保留预拍开关，拍摄条件满足时恢复预拍。
- Uses the native JPEG write queue for pre-captured frames and the H+ burst after a full press. A full press follows the Image review setting, and releasing a pre-capture-only press returns to live view. A later build of this version keeps the switch enabled and resumes buffering when the shooting conditions are met.
- 实拍序列保存 77 张 JPEG，其中 4 张来自全按前的缓存，73 张来自后续连拍。
- The camera example saved 77 JPEGs, including four frames buffered before the full press and 73 from the subsequent burst.

### v0.1.0-preview.17

- 首次发布 JPEG 预拍摄。静音 H+ 连拍可保留全按前 0.3、0.5、0.7 或 1.0 秒的照片，可用半按快门、AF-ON 或两者启动缓存。
- Added JPEG pre-capture for silent H+ bursts with a 0.3, 0.5, 0.7, or 1.0 second window. Buffering can start with a half-press, AF-ON, or either control.
- 全按时将窗口内的照片和后续 H+ 连拍保存为 JPEG，机身的图像品质选项可继续保留原有设置。
- A full press saves the buffered window and subsequent H+ burst as JPEGs while preserving the camera's image-quality setting.
