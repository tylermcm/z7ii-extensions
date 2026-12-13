# U1、U2、U3 扩展设置

从 v0.35.0 起，原厂「保存用户设定」也会把扩展设置保存到 U1、U2 或 U3。在普通档（例如 M）调好设置后，进入「设定菜单 → 保存用户设定」，选择目标 U 档并确认。拨到该 U 档时，相机会恢复该档的值。在 U 档内直接修改设置，也会保存到当前档。

| 菜单 | 随 U 档保存的设置 |
| --- | --- |
| 照片拍摄 | 预拍摄、像素变化拍摄、陷阱对焦、照片拍摄加亮显示、遮挡后找回主体、增强人脸识别、自定义宽区域 AF、构图辅助、静音拍摄快门声音、星光视图 |
| 视频拍摄 | RAW 视频录制及其子项、视频慢门、提升视频码率、画面尺寸中的 Open Gate |
| 设定 | 双击 ISO 快捷切换 |

每个功能单独保存一份 CFG，位置是实际加载 `Z72APP.BIN` 的卡上的 `EXTENSIONS/U1/`、`EXTENSIONS/U2/` 或 `EXTENSIONS/U3/`。FAT32 卡使用 `Z72EXT/`。普通档和全局选项使用顶层设置目录。某个 U 档缺少对应的 CFG 时，该功能沿用普通档设置。升级后重新执行「保存用户设定」即可把新增项目保存到该档。

原厂「设定菜单 → 重设用户设定」会清除所选档目录下的模块 CFG 和对应的临时文件与备份。其他 U 档和普通档的设置保留。

预拍摄和像素变化拍摄会在当前拍摄结束后恢复设置。RAW 内录、视频慢门和 Open Gate 会等待录制管线可切换。参考图、快门音 WAV 和像素变化拍摄的校准文件仍由各档共享。构图辅助的 f2 按键分配属于全局自定义控制。

**实机验证。** 在 Z 7II 上确认预拍摄和 RAW 内录可以随 U 档切换，重设 U1 只清理 U1 的模块 CFG。

## English

Starting with v0.35.0, **Setup Menu → Save user settings** also saves extension settings to U1, U2, or U3. Set up the camera in a regular mode such as M, choose a U slot, and confirm. Turning the dial to that slot restores its settings. Editing an extension setting while in a U mode saves it to that slot.

| Menu | Settings that follow U modes |
| --- | --- |
| Photo Shooting | Pre-capture, pixel shift shooting, trap focus, photo highlight display, reacquire after occlusion, enhanced face detection, custom wide-area AF, composition reference, silent shutter sound, and Starlight view |
| Movie Shooting | RAW video recording and its options, movie slow shutter, increased video bitrate, and Open Gate under frame size |
| Setup | Double-press ISO shortcut |

Each extension has a separate CFG under `EXTENSIONS/U1/`, `EXTENSIONS/U2/`, or `EXTENSIONS/U3/` on the card that loaded `Z72APP.BIN`. FAT32 cards use `Z72EXT/`. Regular modes and global options use the top-level settings folder. A U mode uses the regular-mode value for any file it does not have. Run **Save user settings** again after upgrading to save the new options to an existing slot.

**Setup Menu → Reset user settings** clears the selected slot’s module CFGs and their temporary and backup files. The other U slots and regular-mode settings are preserved.

Pre-capture and pixel shift wait for the current capture to finish. RAW video, movie slow shutter, and Open Gate wait until the recording pipeline can switch. Reference images, shutter WAVs, and pixel-shift calibration files are shared across modes. The composition-reference f2 button assignment is a global custom control.

**Hardware verified.** A Z 7II test confirmed that pre-capture and RAW video follow U modes, and resetting U1 clears only the U1 module settings.
