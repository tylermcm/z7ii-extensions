# 非 CPU 镜头自定义焦距 / Custom focal length for non-CPU lenses

[简体中文](#简体中文) · [English](#english)

## 简体中文

从 v0.49.0 起，Z 7II 可为 1 至 20 号非 CPU 镜头分别保存焦距，精度为 0.1 mm。换镜头时，按住分配了「选择非 CPU 镜头编号」的按钮并转动指令拨盘，就能按编号切换。取景画面会显示所选镜头的焦距和最大光圈。

### 设置焦距

1. 打开「设定菜单 → 非 CPU 镜头数据」，先选「镜头编号」。
2. 选中「焦距（mm）」后按右键，或点触焦距数值，进入独立编辑页。黄色数字框表示当前选中的数位。
3. 左右选位，上下改值。也可点选数字，再点屏幕上的 **−** 或 **+**。最大值为 4000.0 mm，设为 0000.0 可清空该编号的焦距。
4. 按 **OK** 保存焦距并返回，或按 **MENU** 取消本次编辑。若还调整了镜头编号或最大光圈，在「非 CPU 镜头数据」页再按一次 **OK** 确认。

例如，将 1 号设为 90 mm、2 号设为 55 mm。即使原厂预设列表中没有 90 mm，拨盘切回 1 号时也会显示 `90mm`。这组设置已在 Z 7II 上实机验证。

<a href="images/non-cpu-lens/focal-length.png"><img src="images/non-cpu-lens/focal-length.png" alt="Z 7II 焦距编辑页，镜头编号 01，焦距 0090.0 mm / Z 7II focal length editor, lens 01 set to 90.0 mm" width="540"></a>

焦距保存在加载模块的卡上。exFAT 卡使用 `EXTENSIONS/LENSES.CFG`，FAT32 卡使用 `Z72EXT/LENSES.CFG`。更换模块加载卡时，一起复制该文件即可保留自定义焦距。

## English

Starting with v0.49.0, the Z 7II can store focal lengths for 20 non-CPU lenses in 0.1 mm increments. To switch lenses, hold a button assigned to **Choose non-CPU lens number** and rotate a command dial. The shooting display shows the selected lens’s focal length and maximum aperture.

### Set the focal length

1. Open **Setup menu → Non-CPU lens data** and choose a **Lens number**.
2. Highlight **Focal length (mm)** and press right, or tap the value to open the editor. The yellow box marks the selected digit.
3. Press left or right to select a digit and up or down to change it. You can also tap a digit and then tap **−** or **+**. The maximum is 4000.0 mm. Set the value to 0000.0 to clear the focal length for this number.
4. Press **OK** to save the focal length and return, or **MENU** to cancel the edit. If you also changed the lens number or maximum aperture, press **OK** again on the **Non-CPU lens data** screen to confirm those changes.

With lens 1 set to 90 mm and lens 2 to 55 mm, switching back to lens 1 shows `90mm` even though 90 mm is absent from the factory list. This pair was verified on a Z 7II. [On-camera editor](images/non-cpu-lens/focal-length.png)

The card that loads the module stores the focal lengths in `EXTENSIONS/LENSES.CFG` on exFAT or `Z72EXT/LENSES.CFG` on FAT32. Copy this file when moving the module to another card.
