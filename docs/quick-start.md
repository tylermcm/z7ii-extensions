# 快速开始 / Quick Start

[简体中文](#简体中文) | [English](#english)

## 简体中文

### 使用前说明

**刷机有风险，请谨慎操作。修改版固件和原生模块可能导致死机、数据丢失、硬件损坏，甚至相机无法启动（变砖），可能需要专业维修。** 已有实机验证不代表所有相机和使用场景均安全。

操作前请备份数据，核对机型、固件版本及文件校验值，确保电量充足，切勿中断固件更新。如果无法理解或接受上述风险，请勿刷入或使用。使用风险由使用者自行承担；本项目不提供任何担保，详见 [MIT 许可证](../LICENSE)。

### R5 升级建议

首次安装请使用 `1.70-r5.1`。已安装 `1.70-r5` 时，按「设定菜单 → 自定义固件版本」显示的模块加载卡决定是否升级。

- **CFexpress Type B／XQD（`BIN: CFB`）**　无需升级宿主。保留 R5，更新卡上的四个 BIN 即可。
- **SD（`BIN: SD`）**　建议升级到 R5.1，并更新卡上的四个 BIN。R5.1 支持提前读取入口文件、分阶段重试和按 MENU 唤醒加载。

以实际加载模块的卡为准，与照片或视频的保存位置无关。若两卡都能加载，R5 优先 SD，R5.1 优先 CFexpress／XQD。升级后请复查 `BIN` 和该卡上的配置。

已安装 R5.1 时只需更新卡包。R5.1 请配合 v0.49.0 或更新的卡包。

```mermaid
flowchart TD
    host{"当前安装状态"}
    host -->|首次安装或宿主早于 r5| flash["安装 1.70-r5.1 宿主"]
    host -->|R5，SD 加载| upgrade["建议升级到 R5.1"]
    host -->|R5，CFexpress 或 XQD 加载| copy["在同一卡根目录更新四个 BIN"]
    host -->|已安装 R5.1| copy
    upgrade --> copy
    flash --> copy
```

[刷入宿主固件](#刷入宿主固件) · [复制模块](#复制模块)

### 刷入宿主固件

在 macOS 上，可[本地构建 Z7II Tools](../tools/macos/README.md#简体中文)，从菜单栏选择 **Language / 语言 → 简体中文**。打开「相机更新 → 宿主固件」，选择尼康原厂 `Z7_2_0170.bin` 和另一个输出文件夹，点击「生成宿主固件」。生成后点击「复制到存储卡…」写入卡根目录。升级完成后关机，从卡中移走升级文件，再按下文将四个 BIN 复制到卡根目录。以下生成器截图为 Windows 版。

#### 下载最新固件生成器

从 [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases) 下载 [build-master.exe](https://github.com/JKWTCN/z7ii-extensions/releases/latest/download/build-master.exe)

![在 GitHub Release 中下载 build-master.exe](images/quick-start/download-build-master.png)

#### 下载尼康原厂固件

目前尼康原厂固件最新版本为 C 1.70 ,选择 Windows 版本进行下载.

#### 构建宿主固件

打开生成器并确认窗口显示 `1.70-r5.1`，选择原厂 C 1.70 文件与输出位置，然后点击「生成宿主固件」。

生成成功后在选择的输出位置找到宿主固件.

![宿主固件生成成功界面](images/quick-start/build-host-firmware.png)

#### 刷入宿主固件

把宿主固件复制到卡根目录,刷入流程和尼康原厂流程一致.

> 刷入前请检查电池电量足够,并且中途不要关机.
> 建议拔插副厂镜头和转接环.
> 如果已经存在 Z72APP.BIN 的话,建议升级的时候暂时移除 Z72APP.BIN.
> 不要在晚上刷机.

### 复制模块

从 [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases) 下载并解压标准卡载包，按包内的 `SHA256SUMS` 校验文件。

等待写卡结束，关机并取出电池。备份卡上的同名文件，将下表的四个 BIN 从同一发布包一起复制到**同一张卡的根目录**。按需复制其余资源。

| 文件 | 用途 |
| --- | --- |
| `Z72APP.BIN` | 宿主加载的主侧卡载入口 |
| `Z72MAIN.BIN` | 主侧独立内存中的功能模块 |
| `Z72SLV.BIN` | 宿主加载的副侧卡载入口 |
| `Z72SMAIN.BIN` | 副侧独立内存中的功能模块 |
| `LUT/` | [照片 3D LUT](3d-lut.md) 的同名 `.LUT` 和 `.Y3D` 文件 |
| `Z72NPCAL.BIN` | 风味灵活颜色校准文件 |
| `SHUTTER1.WAV` 至 `SHUTTER5.WAV` | 五个自定义快门声样例 |

使用 [ASPEC 备用路径](card-installation.md#aspec-备用路径) 时，根目录保留两个卡载入口。只有 `Z72MAIN.BIN` 和 `Z72SMAIN.BIN` 都不在根目录时，加载器才会读取同卡的 `ASPEC/COREM.APM` 和可选的 `ASPEC/CORES.APM`。

开机后在「设定菜单 → 自定义固件版本」查看宿主版本、模块版本和本次加载模块的卡。 [双卡加载顺序和配置目录](#配置目录)

r5.1 支持按 MENU 唤醒并加载模块。请配合 v0.49.0 或更新的卡包。使用 r5 时，请先半按快门进入取景。

> **从 SD 卡加载模块时**，相机从待机唤醒后，请等待读卡模块完成初始化。根据 SD 卡性能，通常需要 **1–10 秒**。若暂时看不到扩展菜单，稍后重新打开「设定菜单」查看。[常见问题](card-installation.md#快速问答)

### 通过 USB 更新正式模块

装好 v0.49.0 的四个 BIN 后，在「设定菜单」开启「开发者模式」，用 USB 连接 Windows 电脑，打开 ztools v0.4.0 或更新版本的「相机 USB 模块管理」。核对启动卡后即可更新、卸载或重新安装正式模块。USB 卸载保留卡载入口。若要管理照片和其他普通文件，在「相机卡上文件」中选择目标卡。 [操作说明](developer-mode.md#在-ztools-里通过-usb-管理正式模块)

### 配置目录

在「自定义固件版本」中用 `BIN: SD` 或 `BIN: CFB` 确认本次加载卡。从 v0.33.2 起，配置目录由这张卡的文件系统决定。

```mermaid
flowchart TD
    both["两张卡都已就绪且都有 Z72APP.BIN"] -->|r5| sd["BIN: SD"]
    both -->|r5.1| cfb["BIN: CFB"]
    one["只有一张卡可加载 Z72APP.BIN"] --> loaded["从该卡加载 · BIN: SD 或 BIN: CFB"]
    sd --> folder["配置和日志保存在本次加载卡"]
    cfb --> folder
    loaded --> folder
    folder -->|exFAT| exfat["EXTENSIONS/"]
    folder -->|FAT32| fat32["Z72EXT/"]
```

`BIN: CFB` 表示 CFexpress／XQD 卡。首次保存设置或导出日志时才会自动建目录。更改主插槽不会改变保存位置。

| 文件系统 | 双击 ISO 设置示例 | 导出的诊断日志 |
| --- | --- | --- |
| FAT32 | `Z72EXT/ISO.CFG` | `Z72EXT/Z72DGnnn.LOG` |
| exFAT | `EXTENSIONS/ISO.CFG` | `EXTENSIONS/Z72DGnnn.LOG` |

功能文档中以 `EXTENSIONS/` 开头的路径，在 FAT32 卡上将目录名换成 `Z72EXT/`，文件名不变。若 FAT32 卡上已有 `EXTENSIONS/`，关机后用电脑将需要保留的 CFG 复制到同卡的 `Z72EXT/`。复制前先备份同名文件。exFAT 卡无需迁移。

从 v0.35.0 起，原厂「保存用户设定」也会将扩展 CFG 保存到加载卡上的 U1、U2 或 U3 子目录。 [U 档扩展设置](user-settings.md)

从 v0.30.0 以前的版本升级时，原先只保存在 `Z72APP.CFG` 的选项请在机内重新设置。旧文件可留作回退。

## English

### Before you begin

**Flash at your own risk. Modified firmware and native modules can cause crashes, data loss, hardware damage, or an unbootable camera (bricking). Professional repair may be required.** Testing on a camera cannot guarantee safe operation on every camera or in every situation.

Back up your data, check the camera model, firmware version, and file checksums, and make sure the battery has enough charge. Keep the camera powered on throughout the firmware update. Proceed only if you understand and accept the risks. The project is provided without warranty. See the [MIT License](../LICENSE).

### Upgrading from R5

For a first installation, use `1.70-r5.1`. If you have `1.70-r5`, check the module card under **Setup Menu → Custom firmware version**.

- **CFexpress Type B/XQD (`BIN: CFB`)** — No host upgrade is needed. Keep R5 and update all four BIN files on the card.
- **SD (`BIN: SD`)** — We recommend upgrading to R5.1 and updating all four BIN files. R5.1 preloads the entry file, adjusts retry intervals and starts loading on MENU wake.

Use the module card, regardless of where photos or videos are stored. When both cards can load modules, R5 prefers SD and R5.1 prefers CFexpress/XQD. After upgrading, check the BIN indicator and settings on the selected card.

On R5.1, update just the card package. Use v0.49.0 or later.

```mermaid
flowchart TD
    host{"Current setup"}
    host -->|First installation or host older than r5| flash["Install host 1.70-r5.1"]
    host -->|R5 with SD| upgrade["Upgrade to R5.1 recommended"]
    host -->|R5 with CFexpress or XQD| copy["Update all four BIN files on the same card"]
    host -->|Already on R5.1| copy
    upgrade --> copy
    flash --> copy
```

[Install the host firmware](#install-the-host-firmware) · [Copy the module](#copy-the-module)

### Install the host firmware

On macOS, [build Z7II Tools locally](../tools/macos/README.md#camera-update). In **Camera Update → Host firmware**, select Nikon’s original `Z7_2_0170.bin`, choose a separate output folder and click **Build Host Firmware**. Use **Copy to Card…** to prepare the card. After the camera finishes updating, turn it off, move the update BIN off the card and follow the instructions below to copy all four BIN files. The screenshots below show the Windows workflow.

#### Download the host firmware builder

Open [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases), select the latest release, and download the latest [build-master.exe](https://github.com/JKWTCN/z7ii-extensions/releases/latest/download/build-master.exe).

![Download build-master.exe from the GitHub release assets](images/quick-start/download-build-master.png)

#### Download the original Nikon firmware

Download Nikon's original C 1.70 firmware for the Z 7II. Choose the Windows version.

#### Build the host firmware

Open the builder and check that it shows `1.70-r5.1`. In **Original firmware**, select the original C 1.70 firmware file. In **Host firmware output**, choose where to save the generated file. Click **Build host firmware**.

When the build succeeds, the generated firmware is available at the output location you selected.

![The host firmware builder shows a successful build](images/quick-start/build-host-firmware.png)

#### Flash the host firmware

Copy the generated host firmware to the root of the memory card and follow Nikon's standard firmware update procedure.

> Check that the battery has enough charge before starting and keep the camera powered on throughout the update.
>
> Remove and reattach any third-party lens or mount adapter before updating.
>
> If the card already contains `Z72APP.BIN`, temporarily remove it before updating.
>
> Avoid flashing the firmware at night.

### Copy the module

Download the standard card package from [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases), extract it, and verify the files with the included `SHA256SUMS`.

Wait for card activity to stop, turn off the camera, and remove the battery. Back up the existing files with matching names. Copy all four BIN files below from the same release to the **root of the same card**, along with any resources you need.

| File | Purpose |
| --- | --- |
| `Z72APP.BIN` | Main card entry point loaded by the host |
| `Z72MAIN.BIN` | Main feature module in dedicated memory |
| `Z72SLV.BIN` | Secondary card entry point loaded by the host |
| `Z72SMAIN.BIN` | Secondary feature module in dedicated memory |
| `LUT/` | Matching `.LUT` and `.Y3D` files for [photo 3D LUTs](3d-lut.md#english) |
| `Z72NPCAL.BIN` | Flexible Color calibration file |
| `SHUTTER1.WAV` through `SHUTTER5.WAV` | Five sample custom shutter sounds |

For [ASPEC fallback](card-installation.md#aspec-fallback), keep both card entry points in the root. The loader reads `ASPEC/COREM.APM` and the optional `ASPEC/CORES.APM` on the same card only when both `Z72MAIN.BIN` and `Z72SMAIN.BIN` are absent from the root.

Turn on the camera and open **Setup Menu → Custom firmware version** to check the host firmware, module version, and which card loaded the module. [Card priority and settings folder](#settings-folder)

Host r5.1 can load modules when you wake the camera with MENU. Use v0.49.0 or newer card modules. On r5, half-press the shutter to enter live view first.

> **If you load modules from SD**, allow **1–10 seconds** after wake-up for the card reader to initialize. The time varies with SD card performance. If the extension menus are missing, reopen **Setup Menu** after the wait. [Quick Q&A](card-installation.md#quick-qa)

### Update stable modules over USB

After installing all four v0.49.0 BIN files, enable **Developer mode** in the Setup Menu. Connect the camera to a Windows PC and open **Camera USB Modules** in ztools v0.4.0 or later. Check the startup card before updating, uninstalling or reinstalling stable modules. USB removal keeps both loaders on the card. To manage photos and other files, choose the target slot under **Camera Card Files**. [Instructions](developer-mode.md#manage-stable-modules-in-ztools)

### Settings folder

Check `BIN: SD` or `BIN: CFB` under **Custom firmware version** to identify the card that loaded the module. Starting with v0.33.2, the settings folder depends on that card's file system.

```mermaid
flowchart TD
    both["Both cards are ready and contain Z72APP.BIN"] -->|r5| sd["BIN: SD"]
    both -->|r5.1| cfb["BIN: CFB"]
    one["Only one card has a loadable Z72APP.BIN"] --> loaded["Load from that card · BIN: SD or BIN: CFB"]
    sd --> folder["Save settings and logs on the module card"]
    cfb --> folder
    loaded --> folder
    folder -->|exFAT| exfat["EXTENSIONS/"]
    folder -->|FAT32| fat32["Z72EXT/"]
```

`BIN: CFB` indicates a CFexpress/XQD card. The camera creates the folder the first time you save a setting or export a log. Changing the primary slot does not change where the module saves files.

| File system | Double-press ISO settings | Exported diagnostic logs |
| --- | --- | --- |
| FAT32 | `Z72EXT/ISO.CFG` | `Z72EXT/Z72DGnnn.LOG` |
| exFAT | `EXTENSIONS/ISO.CFG` | `EXTENSIONS/Z72DGnnn.LOG` |

For FAT32 cards, replace `EXTENSIONS/` with `Z72EXT/` in the feature guides. File names stay the same. If your FAT32 card already has an `EXTENSIONS/` folder, turn off the camera and use a computer to copy the CFG files you want to keep into `Z72EXT/` on the same card. Back up any files with matching names first. No migration is needed on exFAT.

Starting with v0.35.0, **Save user settings** also saves extension CFGs to the U1, U2, or U3 folder on the module card. [U-mode extension settings](user-settings.md#english)

When upgrading from a version earlier than v0.30.0, reapply any settings previously stored only in `Z72APP.CFG`. Keep that file for rollback.
