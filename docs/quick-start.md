# 快速开始 / Quick Start

[简体中文](#简体中文) | [English](#english)

## 简体中文

### 使用前说明

**刷机有风险，请谨慎操作。修改版固件和原生模块可能导致死机、数据丢失、硬件损坏，甚至相机无法启动（变砖），可能需要专业维修。** 已有实机验证不代表所有相机和使用场景均安全。

操作前请备份数据，核对机型、固件版本及文件校验值，确保电量充足，切勿中断固件更新。如果无法理解或接受上述风险，请勿刷入或使用。使用风险由使用者自行承担；本项目不提供任何担保，详见 [MIT 许可证](../LICENSE)。

装好兼容的宿主固件后，日常更新只需更换卡上模块。

主模块支持 `1.70-r4` 和 `1.70-r5`。照片 3D LUT、胶片模拟，以及使用副 E6 的鸟类、飞机和车辆 AF，需要 `1.70-r5`。从 v0.42.0 起，实验性的增强动物识别也需要 `1.70-r5` 和配对主、副模块。可在「设定菜单 → 自定义固件版本」查看已安装的宿主。 [双 E6 主体 AF](bird-af.md#v0320-双-expeed-6--dual-expeed-6)

```mermaid
flowchart TD
    host{"当前安装状态"}
    host -->|首次安装或宿主早于 r4| flash["安装 1.70-r5 宿主"]
    host -->|已有 r4| secondary{"是否使用 r5 专属功能？"}
    host -->|已有 r5| copy["复制或更新卡上模块"]
    secondary -->|是| flash
    secondary -->|否| copy
    flash --> copy
```

[刷入宿主固件](#刷入宿主固件) · [复制模块](#复制模块)

### 刷入宿主固件

在 macOS 上，可[本地构建 Z7II Tools](../tools/macos/README.md#简体中文)，从菜单栏选择 **Language / 语言 → 简体中文**。打开「相机更新 → 宿主固件」，选择尼康原厂 `Z7_2_0170.bin` 和另一个输出文件夹，点击「生成宿主固件」。生成后点击「复制到存储卡…」写入卡根目录。升级完成后关机，从卡中移走升级文件，再通过「卡上模块」复制配对模块。以下生成器截图为 Windows 版。

#### 下载最新固件生成器

在 [最新构建](https://github.com/JKWTCN/z7ii-extensions/releases) 中找到最新的版本.下载最新的 [build-master.exe](https://github.com/JKWTCN/z7ii-extensions/blob/main/releases/build-master.exe)

![在 GitHub Release 中下载 build-master.exe](images/quick-start/download-build-master.png)

#### 下载尼康原厂固件

目前尼康原厂固件最新版本为 C 1.70 ,选择 Windows 版本进行下载.

#### 构建宿主固件

打开 [build-master.exe](https://github.com/JKWTCN/z7ii-extensions/blob/main/releases/build-master.exe),然后选中原厂 C 1.70 固件位置和输出宿主固件位置,点击生成宿主固件.

生成成功后在选择的输出位置找到宿主固件.

![宿主固件生成成功界面](images/quick-start/build-host-firmware.png)

#### 刷入宿主固件

把宿主固件复制到卡根目录,刷入流程和尼康原厂流程一致.

> 刷入前请检查电池电量足够,并且中途不要关机.
> 建议拔插副厂镜头和转接环.
> 如果已经存在 Z72APP.BIN 的话,建议升级的时候暂时移除 Z72APP.BIN.
> 不要在晚上刷机.

### 复制模块

复制 [release](https://github.com/JKWTCN/z7ii-extensions/tree/main/releases/latest) 文件夹中内容或者 [github release ](https://github.com/JKWTCN/z7ii-extensions/releases)中最新版本的 zip 解压到卡的根目录.

![在 GitHub Release 中下载模块 ZIP](images/quick-start/download-module-zip.png)

复制好后,你的卡的根目录应该是这样子的.

![复制模块后的存储卡根目录](images/quick-start/card-root-after-copy.png)

| 名字                      | 用途                                            |
| ------------------------- | ----------------------------------------------- |
| Z72APP.BIN                | 核心模块,移除后恢复原厂功能                     |
| Z72SLV.BIN                | 照片 3D LUT 和胶片模拟必需的副 E6 模块，也可用于鸟类、飞机和车辆 AF。与配对的主模块放在同一卡根目录 |
| `LUT/` | [照片 3D LUT](3d-lut.md) 的同名 `.LUT` 和 `.Y3D` 文件。需 r5 和配套双模块 |
| Z72NPCAL.BIN              | 风味灵活颜色校准文件,如果不使用该功能,可不复制. |
| SHUTTER1.WAV-SHUTTER5.WAV | 5 个自定义快门声样例                            |

开机后在「设定菜单 → 自定义固件版本」查看宿主版本、模块版本和本次加载模块的卡。[双卡加载顺序和配置目录](#配置目录)

### 配置目录

在「自定义固件版本」中用 `BIN: SD` 或 `BIN: CFB` 确认本次加载卡。从 v0.33.2 起，配置目录由这张卡的文件系统决定。

```mermaid
flowchart TD
    both["两张卡都已就绪且都有 Z72APP.BIN"] --> sd["优先从 SD 加载 · BIN: SD"]
    one["只有一张卡可加载 Z72APP.BIN"] --> loaded["从该卡加载 · BIN: SD 或 BIN: CFB"]
    sd --> folder["配置和日志保存在本次加载卡"]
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

Once a compatible host is installed, update the extensions by replacing the module on the memory card.

The main module supports host firmware `1.70-r4` and `1.70-r5`. Photo 3D LUTs, Film simulation, and second-processor support for Bird, Aircraft, or Vehicle AF require `1.70-r5`. Starting with v0.42.0, experimental Enhanced animal detection also requires `1.70-r5` and matching modules. To check the installed host, open **Setup Menu → Custom firmware version**. [Dual EXPEED 6 subject AF](bird-af.md#v0320-双-expeed-6--dual-expeed-6)

```mermaid
flowchart TD
    host{"Current setup"}
    host -->|First installation or host older than r4| flash["Install the 1.70-r5 host"]
    host -->|Host r4| secondary{"Need a feature that requires r5?"}
    host -->|Host r5| copy["Copy or update the modules on the card"]
    secondary -->|Yes| flash
    secondary -->|No| copy
    flash --> copy
```

[Install the host firmware](#install-the-host-firmware) · [Copy the module](#copy-the-module)

### Install the host firmware

On macOS, [build Z7II Tools locally](../tools/macos/README.md#camera-update). In **Camera Update → Host firmware**, select Nikon’s original `Z7_2_0170.bin`, choose a separate output folder and click **Build Host Firmware**. Use **Copy to Card…** to prepare the card. After the camera finishes updating, turn it off, move the update BIN off the card and use **Card modules** to copy the matched pair. The screenshots below show the Windows workflow.

#### Download the host firmware builder

Open [GitHub Releases](https://github.com/JKWTCN/z7ii-extensions/releases), select the latest release, and download the latest [build-master.exe](../releases/build-master.exe).

![Download build-master.exe from the GitHub release assets](images/quick-start/download-build-master.png)

#### Download the original Nikon firmware

Download Nikon's original C 1.70 firmware for the Z 7II. Choose the Windows version.

#### Build the host firmware

Open [build-master.exe](../releases/build-master.exe). In **Original firmware**, select the original C 1.70 firmware file. In **Host firmware output**, choose where to save the generated file. Click **Build host firmware**.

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

Copy the contents of the [latest release folder](../releases/latest/) to the root of the memory card, or extract the module ZIP from the latest [GitHub release](https://github.com/JKWTCN/z7ii-extensions/releases) there.

![Select the module ZIP from the GitHub release assets](images/quick-start/download-module-zip.png)

After copying the files, the root of the memory card should look like this.

![Memory card root after copying the module files](images/quick-start/card-root-after-copy.png)

| Filename | Purpose |
| --- | --- |
| `Z72APP.BIN` | Main module. Removing it restores the camera's original functionality. |
| `Z72SLV.BIN` | Required for photo 3D LUTs and Film simulation. Also supports Bird, Aircraft, and Vehicle AF on the second EXPEED 6. Place it beside the matching main module in the root of the same card. |
| `LUT/` | Matching `.LUT` and `.Y3D` files for [photo 3D LUTs](3d-lut.md#english). Requires r5 and both modules. |
| `Z72NPCAL.BIN` | Flexible Color calibration file. Optional if you do not use Flexible Color. |
| `SHUTTER1.WAV–SHUTTER5.WAV` | Five sample custom shutter sounds. |

Turn on the camera and open **Setup Menu → Custom firmware version** to check the host firmware, module version, and which card loaded the module. [Card priority and settings folder](#settings-folder)

### Settings folder

Check `BIN: SD` or `BIN: CFB` under **Custom firmware version** to identify the card that loaded the module. Starting with v0.33.2, the settings folder depends on that card's file system.

```mermaid
flowchart TD
    both["Both cards are ready and contain Z72APP.BIN"] --> sd["SD takes priority · BIN: SD"]
    one["Only one card has a loadable Z72APP.BIN"] --> loaded["Load from that card · BIN: SD or BIN: CFB"]
    sd --> folder["Save settings and logs on the module card"]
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
