# Z7II Extensions 安装指南与快速问答 / Installation Guide and Quick Q&A

[简体中文](#简体中文) · [English](#english)

## 简体中文

### 安装步骤

1. **确认宿主版本。** 首次安装请使用 `1.70-r5.1`。已安装 R5 时，**从 CFexpress Type B／XQD 加载模块无需升级宿主，从 SD 加载模块建议升级至 R5.1**。 [图文安装指南](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/quick-start.md#刷入宿主固件)
2. **解压并核对文件。** 从 [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases) 下载卡载包，用包内的 `SHA256SUMS` 核对文件。
3. **复制到卡上。** 等待相机写卡结束，关机并取出电池。备份卡上的同名文件，再将同一个包里的 `Z72APP.BIN`、`Z72MAIN.BIN`、`Z72SLV.BIN` 和 `Z72SMAIN.BIN` 一起复制到**同一张卡的根目录**。使用风味灵活颜色时，同时复制 `Z72NPCAL.BIN`。自定义快门音文件按需复制。
4. **开机确认。** 装回卡和电池，开机后打开「设定菜单 → 自定义固件版本」，核对宿主版本、模块版本和加载卡。

### ASPEC 备用路径

从 v0.49.0 起，卡载入口 `Z72APP.BIN` 支持 ASPEC。已安装 r5.1 的机身无需为此重刷固件。使用标准四个 BIN 的用户可沿用原来的安装方式。

1. 关机断电后，保留卡根目录的 `Z72APP.BIN` 和 `Z72SLV.BIN`。将 `Z72MAIN.BIN` 和 `Z72SMAIN.BIN` 都移出根目录并备份。
2. 在同一张卡上创建 `ASPEC` 目录，将主模块放在 `ASPEC/COREM.APM`（Z72M），副模块放在 `ASPEC/CORES.APM`（Z72S）。镜像格式和校验规则不变。只放主模块也能启动，依赖副核的功能可能不可用。

常规启动优先读取根目录的功能镜像。确认两者都不存在后，加载器立即检查 ASPEC，跳过 SD 卡上 10 次、每次 50 毫秒的重试等待。若根目录只缺一个文件，或出现读取、校验错误，加载器不会切换到 ASPEC，也不会从另一张卡补文件。

### 快速问答

**为什么从待机唤醒后暂时看不到扩展菜单？** 如果从 SD 卡加载模块，唤醒后请等待读卡模块完成初始化。通常需要 **1–10 秒**，具体取决于 SD 卡性能。稍后重新打开「设定菜单」，查看是否出现「自定义固件版本」。

从 v0.46.0 起，SD 卡上的主、副模块文件在打开失败或读取失败且文件已成功关闭时，各自最多重试 10 次，间隔 50 毫秒。每个文件的重试等待最多 500 毫秒，读卡模块初始化和文件操作还需要额外时间。

**待机后可以直接按 MENU 吗？** r5.1 可以。若菜单已显示，加载完成后可重新打开。r5 请先半按快门回到取景，再按 MENU。

**每次更新都要刷机吗？** 已安装 r5 或 r5.1 时，可直接更新卡上的四个 BIN。使用 v0.49.0 卡载入口后，也可用 Windows 版 ztools v0.4.0 通过 USB 更新正式模块。

**独立内存怎么分配？** v0.46.0 起，主模块镜像、BSS 和 [SDK 工作缓冲](../extensions/sdk/core/work_buffer.h)共用 `0xAC200000–0xAF0FFFFF`（47 MiB），读卡暂存使用 `0xAF100000–0xAF1FFFFF`（1 MiB）。副核模块使用 `0xC0100000–0xC0FFFFFF`（15 MiB）。主副核均沿用 r5 的原厂内存池容量。

**哪些功能还会使用原厂内存？** 菜单、音效、构图参考图、截图、JPEG 像素备份、[机内合成](advanced-pixel-shift/CAMERA_INTEGRATION.md#memory)和视频工作缓冲优先使用主核独立区。48 MiB 包含程序和读卡暂存，实际可用空间还会随已加载的资源变化。

- Open Gate、视频慢门和 RAW 视频的帧缓冲在独立区不足时可从原厂通用池或堆补足。Open Gate 的工作帧会给待机截图留出 6 MiB 空间。
- 预拍沿用原厂影像池。Open Gate 录制时追加的帧和 64 MiB LUT 直查表也保留原有影像池分配方式。
- 无线辅助程序、浏览器相册和 FTP 的大容量发送缓冲，以及机内合成的跨核回写缓冲，需要使用对应处理器都能访问的共享地址。

**为什么没有显示扩展菜单，或者显示的还是旧版本？** 如果用过 USB 安装或卸载，先在 ztools 的「相机 USB 模块管理」里查看正式模块选择和当前运行版本。USB 卸载后可在此重装。手动安装时，请检查四个 BIN 是否来自同一版本、是否都在同一张卡的根目录。两张卡都可用且都有 `Z72APP.BIN` 时，r5 优先 SD，r5.1 优先 CFexpress／XQD。版本页的 `BIN: SD` 表示 SD 卡，`BIN: CFB` 表示 CFexpress／XQD 卡。

**设置和日志保存在哪里？** 保存在实际加载模块的那张卡上。exFAT 卡使用 `EXTENSIONS/`，FAT32 卡使用 `Z72EXT/`。更新时保留这个目录。

**某项扩展严重影响拍摄怎么办？** 在「设定菜单 → 功能开关 → 功能列表」取消勾选该项，等写卡结束后关机，拔插电池后开机复查。[功能开关使用说明](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/feature-modules.md)

**如何启用开发者模式？** 从 v0.47.0 起，在设定菜单最下面选择「开发者模式」。v0.49.0 起，繁体中文界面显示「開發者模式」，非中文界面显示「Developer mode」。默认 OFF。开关和 USB 上传的试启动包保存在启动卡上。v0.48.0 起可用 `deploy` 直接换包，只需重启一次。试用结束后，确认 `boot-status` 中的 `queued` 为空，再用 `restart` 回到稳定组合。 [使用说明](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/developer-mode.md)

v0.49.0 起，开启开发者模式会允许已连接的电脑读写两张卡上的普通文件并管理正式模块。请仅连接可信电脑，用完后关闭。 [USB 日志与文件](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/usb-files.md)

**怎么退回上一个版本？** 等待写卡结束，关机并取出电池。移走这次安装的四个 BIN，再把备份的上一版文件恢复到卡根目录。

## English

### Installation

1. **Check the host firmware.** Use `1.70-r5.1` for a first installation. **If you have R5, keep it for CFexpress Type B/XQD loading. We recommend upgrading to R5.1 for SD loading.** [Illustrated installation guide](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/quick-start.md#install-the-host-firmware)
2. **Extract and verify the files.** Download the card package from [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases) and verify the files with the included `SHA256SUMS`.
3. **Copy the files to the card.** Wait for card activity to stop, turn off the camera, and remove the battery. Back up existing files with the same names. Copy `Z72APP.BIN`, `Z72MAIN.BIN`, `Z72SLV.BIN`, and `Z72SMAIN.BIN` from the same package to the **root of the same card**. Include `Z72NPCAL.BIN` if you use Flexible Color. Copy any custom shutter sounds you want to use.
4. **Check the installation.** Reinsert the card and battery, turn on the camera, and open **Setup Menu → Custom firmware version** to check the host firmware, module version, and active card.

### ASPEC fallback

Starting with v0.49.0, the card loader `Z72APP.BIN` supports ASPEC. Cameras running r5.1 need no firmware update for this feature. Standard four-file installations can stay as they are.

1. With the camera off and the battery removed, keep `Z72APP.BIN` and `Z72SLV.BIN` in the card root. Move both `Z72MAIN.BIN` and `Z72SMAIN.BIN` out of the root and back them up.
2. Create an `ASPEC` folder on the same card. Place the main image at `ASPEC/COREM.APM` (Z72M) and the optional secondary image at `ASPEC/CORES.APM` (Z72S). Image formats and validation rules stay the same. The main module can run alone, though features that need the secondary processor may be unavailable.

Normal startup checks the root first. Once the loader confirms both feature images are absent, it checks ASPEC immediately, skipping the 500 ms SD retry delay. A single missing root file or a read or validation error does not trigger fallback. The loader never combines files from different cards.

### Quick Q&A

**Why are the extension menus missing just after wake-up?** If you load modules from SD, allow **1–10 seconds** after wake-up for the card reader to initialize. The time varies with SD card performance. Then reopen **Setup Menu** and look for **Custom firmware version**.

Starting with v0.46.0, if opening either main or secondary module file on SD fails, or a read fails and the file closes successfully, the loader retries each file up to 10 times at 50 ms intervals. Retry delays total at most 500 ms per file, in addition to card reader initialization and file access time.

**Can I wake the camera with MENU?** Yes on r5.1. Reopen the menu if it appeared before loading finished. On r5, half-press the shutter to enter live view before pressing MENU.

**Do I need to flash the firmware for every update?** With r5 or r5.1 installed, update the four BIN files on the card. With the v0.49.0 loader, you can also update stable modules over USB in ztools v0.4.0 on Windows.

**How is dedicated memory allocated?** Starting with v0.46.0, the main image, BSS and [SDK work buffers](../extensions/sdk/core/work_buffer.h) share `0xAC200000–0xAF0FFFFF` (47 MiB), and card read staging uses `0xAF100000–0xAF1FFFFF` (1 MiB). The secondary module uses `0xC0100000–0xC0FFFFFF` (15 MiB). Both processors keep their r5 factory pool sizes.

**Which features still use factory memory?** Menus, sound effects, composition guides, screenshots, JPEG pixel backups, [in-camera merging](advanced-pixel-shift/CAMERA_INTEGRATION.md#memory) and video work buffers use dedicated main memory first. The 48 MiB window includes program code and card staging. Available space also depends on the assets loaded.

- Open Gate, slow shutter and RAW video can use the factory General or Heap pool for frames that do not fit. Open Gate leaves 6 MiB available for standby screenshots.
- Pre-capture continues to use the factory image pool. Extra frames allocated during Open Gate recording and the 64 MiB direct lookup table also retain their original image pool allocations.
- The wireless service, large TCP send buffers for the browser gallery and FTP, and direct write-back buffers for in-camera merging require shared addresses that both processors involved can access.

**Why is the extension menu missing or the version still old?** After a USB installation or removal, check the selected and running modules in **Camera USB Modules** in ztools. Reinstall there after USB removal. For manual installations, check that all four BIN files come from the same release and are in the root of the same card. When both cards are ready and contain `Z72APP.BIN`, r5 prefers SD and r5.1 prefers CFexpress/XQD. On the version screen, `BIN: SD` means SD and `BIN: CFB` means CFexpress or XQD.

**Where are settings and logs stored?** They stay on the card that loaded the module, in `EXTENSIONS/` on exFAT cards or `Z72EXT/` on FAT32 cards. Keep that folder when updating.

**What if one extension causes a serious problem during shooting?** Uncheck it under **Setup Menu → Feature modules → Feature list**. Wait for card activity to finish, turn the camera off, remove and reinsert the battery, then power on and try again. [Feature modules guide](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/feature-modules.md#english)

**How do I enable Developer mode?** Select **Developer mode** at the bottom of the Setup Menu. In v0.47.0 and v0.48.0, look for **开发者模式** in all languages. It defaults to OFF. The startup card holds the setting and trial pairs staged over USB. From v0.48.0, use `deploy` to switch directly between trials with one restart. To return to the stable pair, check that `boot-status` shows an empty `queued` field, then run `restart`. [Developer mode guide](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/developer-mode.md#english)

In v0.49.0 and later, Developer mode lets a connected computer manage stable modules and read, write or delete ordinary files on either card. Use a trusted computer and turn the mode off when finished. [USB logs and files](https://github.com/JKWTCN/z7ii-extensions/blob/main/docs/usb-files.md#english)

**How do I go back to the previous version?** Wait for card activity to stop, turn off the camera, and remove the battery. Remove the four BIN files you just installed and restore the previous files from your backup to the card root.
