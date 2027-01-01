# 开发者模式

适用于 Nikon Z 7II。首次安装请使用 `1.70-r5.1`。已安装 R5 时，**从 CFexpress Type B／XQD 加载模块无需升级宿主，从 SD 加载模块建议升级至 R5.1**。

通过 USB 自动重启时，R5.1 请使用 v0.49.0 或更新的卡包及配套工具。R5 从 v0.48.0 起支持自动重启，v0.47.0 可手动重启试用。

首次使用时，在设定菜单最下面将「开发者模式」从 OFF 改为 ON，按 OK 保存到启动卡，再用 MTP/PTP 连接电脑。

从 v0.49.0 起，设定菜单中的这一行和子菜单标题随相机语言切换。简体中文显示「开发者模式」，繁体中文显示「開發者模式」，其他语言显示「Developer mode」。切换语言后立即生效。v0.47.0 和 v0.48.0 始终显示简体中文。

## 在 ztools 里通过 USB 管理正式模块

首次使用请把 v0.49.0 发布包的四个 BIN 一起复制到实际启动卡的根目录。Windows 版 ztools v0.4.0 起内置 USB 通信，直接运行 `ztools.exe` 即可。开发脚本与 ztools 各自访问相机，使用 ztools 前请先结束其他 USB 任务。 [下载 ztools](https://github.com/JKWTCN/ztools/releases/latest)

1. 开启「开发者模式」，用 USB 连接一台 Z 7II，打开「相机 USB 模块管理」。页面会标明启动卡、当前运行版本，以及 A 卡（CFexpress／XQD）和 B 卡（SD）各自的模块版本、文件大小和缺失文件。
2. 在「正式模块」里从 GitHub、本地 ZIP 或四个 BIN 所在的文件夹更新。相机将主副核模块写入启动卡的 `Z72DEV` 目录，回读校验后保存选择并重启。请保持供电和 USB 连接，等待 ztools 确认双核就绪。
3. 选择「卸载模块」并确认后，相机会清理正式包及根目录的 `Z72MAIN.BIN` 和 `Z72SMAIN.BIN`，保留 `Z72APP.BIN`、`Z72SLV.BIN` 和开发者模式设置。下次插线后即可在同一页面重装。

如果操作中断，请重新连接并刷新相机状态，按页面提示选择「完成待处理变更」。USB 安装或卸载后，启动卡上的 `USBREL.CFG` 会记录正式模块选择，后续请在 ztools 中管理。切换「相机卡上文件」中的卡槽仅改变文件操作的目标。 [双卡文件管理](usb-files.md#在-ztools-里管理双卡文件)

## 命令行工具

从仓库根目录运行命令。Windows 使用 Python 3.12 和 `comtypes`，通过系统 MTP 驱动控制试启动，以下示例可将 `python3` 换成 `python`。Linux 使用 PyUSB。使用 WSL 时，确保重启后 USB 设备能重新接入同一环境。请只连接一台 Z 7II。

## USB 日志与文件

支持从电脑读取和导出诊断快照、下载主副核异常记录，以及查看、下载和跟踪 A 卡或 B 卡上的文件和目录。见[命令和使用条件](usb-files.md)。

## agent usb 开发者模式调试 skill

v0.49.0 的源码仓库包含 [`$z72-dev`](../.agents/skills/z72-dev/SKILL.md)。在支持仓库 Skill 的编程助手中打开仓库，从项目根目录发起任务。Skill 和脚本留在电脑上。准备好候选包，开启开发者模式，接好 USB 并保持电源开关为 ON，后续无需手动关机。

> $z72-dev 全自动试用 artifacts/candidate，把诊断下载到 artifacts/trial-01，完成后回到稳定组合。

也可以从仓库根目录直接运行其中一条命令。用 `--deploy` 上传新功能组合，或用 `--package` 选择启动卡上已有的八位包号。将示例包号和路径替换为实际值。

```sh
python3 -B .agents/skills/z72-dev/scripts/trial.py --deploy artifacts/candidate --logs artifacts/trial-01
python3 -B .agents/skills/z72-dev/scripts/trial.py --package A8FBB084 --logs artifacts/trial-02
```

工具排一次队，自动切包、等待 USB 重连和双 E6 就绪、采集，再自动重启回到稳定组合。已在运行目标包时跳过首次重启。即使开始时运行的是另一个试用包，收尾目标仍是稳定组合。要保留试用包，请用下文的 `usb-run`。

`--logs` 需要试用包提供 [USB 日志服务](usb-files.md)，下载到电脑上的新目录。也可以把 `--logs 目录` 换成 `-- python3 -B measure.py`，运行自己的前台采集脚本。采集失败时，脚本仍会核对状态并在条件允许时回退。核对 `measurement_exit` 是否为 0，以及 `after_return` 是否显示双核就绪、`queued`、`trial` 和 `running` 均为空。若启动卡、运行包或待启动队列发生变化，工具会停止回退。重启超时先查 `boot-status`，不要重复发起重启。

## 自动换包和回退

将同一次构建的两个功能镜像 `Z72APP.BIN` 和 `Z72SLV.BIN` 放在候选目录，例如 `extensions/build_modules.py` 的成对输出。**不要把含有四个 BIN 的卡载安装目录当作候选目录。** 停止拍摄和传输，等卡灯熄灭，松开快门。重启期间保持电源开关 ON 和 USB 连接。

```sh
python3 -B tools/z72_dev.py boot-status
python3 -B tools/z72_dev.py deploy artifacts/candidate
```

`deploy` 自动识别启动卡，上传到该卡的 `Z72DEV` 目录，机身读回并校验 CRC32 后保存为 `.PAK`。工具安排一次性试启动，等待 USB 重连，核对启动卡、包号和主副 E6 就绪状态。已有排队任务时不会覆盖。

**从试用包 A 切到试用包 B 只需重启一次。** 在 A 运行时直接 `deploy` 新包，或用 `activate PACKAGE_ID` 选择启动卡上已有的 B 再执行 `restart`。相机会直接启动 B，跳过稳定组合。此流程已在 Z 7II 上验证。释放 USB 不会改变当前运行的包。

试用结束后，确认 `queued` 为空，执行以下命令自动回到稳定组合。

```sh
python3 -B tools/z72_dev.py restart
```

| 当前状态 | 操作 |
| --- | --- |
| 已排队 | `restart` 启动排队的包。要取消排队，使用 `rollback`。 |
| 试用包正在运行，未排队 | `restart` 回到稳定组合。`rollback` 本身不会重启。 |
| 稳定组合正在运行，未排队 | 无需重启。`queued`、`trial`、`running` 均为空，`main_ready` 和 `slave_ready` 均为 true。 |

出现忙碌、已有定时唤醒任务或重连超时时，先用 `boot-status` 查看状态，避免重复下发。机身在执行试用包入口前消耗一次性选择记录。若试用包卡死、USB 无法连接，等卡灯熄灭后手动关机再开机。收工后可关闭开发者模式。

## 多个任务共用 USB

v0.48.0 的电脑工具按请求顺序使用同一台相机。部署期间从检查启动卡到双 E6 就绪持续独占，结束后自动释放。编译、分析结果和等待人工操作时，其他任务可以使用相机。

| 命令 | 查看内容 |
| --- | --- |
| `usb-status` | 电脑端的占用任务、进程、对话 ID（如有）、当前阶段、最近活动和等待队列。查询时不连接相机。 |
| `boot-status` | 机身的启动卡、待启动包 `queued`、当前运行包 `running` 和双核状态。查询本身也要排队。 |

多个任务交替测试时，把包号检查和采集放在同一条 `usb-run` 命令内。下面的 `PACKAGE_ID` 代表八位十六进制包号，`measure.py` 代表自己的前台采集脚本。

```sh
python3 -B tools/z72_dev.py usb-status
python3 -B tools/z72_dev.py usb-run --task measure --expect PACKAGE_ID -- python3 -B measure.py
python3 -B tools/z72_dev.py usb-run --task measure --expect PACKAGE_ID --restore -- python3 -B measure.py
python3 -B tools/z72_dev.py usb-run --task measure --deploy artifacts/candidate -- python3 -B measure.py
```

- `--expect` 仅在指定包或 `stable` 正在运行、没有待启动包且双核就绪时执行采集。允许重启时可对已有试用包加 `--restore`，包号不符才切换。已在运行的包无需重启。
- `--deploy` 把新包部署和采集合成一次独占操作。脚本退出后即释放 USB，请将离线分析放到脚本外。普通前台工具可直接用 `usb-run -- 命令 参数`，此时不检查包号。
- 同一 Windows 用户的各工作目录共用 `%LOCALAPPDATA%\Z72\usb`。独立 WSL 进程使用 Linux 队列，和 Windows 工具混用时应从 Windows 用 `usb-run` 包住 WSL 实机步骤，包括 usbipd 接入和交还。未接入调度的第三方程序仍可占用设备。
- 排队默认最多等待 180 秒。连续 60 秒没有记录到活动时，`stalled` 仅作提示，外部程序可能仍在传输。超时不会抢占当前操作。进程退出后系统释放锁，下次查询或排队时清理失效记录。

## 分步操作和其他工具

```sh
python3 -B tools/z72_dev.py check-pair artifacts/candidate
python3 -B tools/z72_dev.py stage artifacts/candidate --card cfb
python3 -B tools/z72_dev.py activate PACKAGE_ID
```

按 `boot-status` 的结果选卡，A 用 `--card cfb`，B 用 `--card sd`。将 `PACKAGE_ID` 换成上传返回的包号。可直接用 `activate` 选择卡上已有的包。然后运行 `restart`，或手动关机、等卡灯熄灭再开机，用 `wait-boot PACKAGE_ID` 或 `wait-boot stable` 核验。

`status`、`preview`、`capture` 使用 PyUSB，后两项还需要 gphoto2。双 E6 GDB 检查点可作为候选包试启动。 [构建及调试说明](../tools/usb_gdb/README.md)

```sh
python3 -B tools/z72_dev.py status
python3 -B tools/z72_dev.py preview artifacts/dev-preview
python3 -B tools/z72_dev.py capture artifacts/dev-capture
```

## English

Use `1.70-r5.1` for a first installation. **If you have R5, keep it for CFexpress Type B/XQD loading. We recommend upgrading to R5.1 for SD loading.**

For automatic USB restarts on R5.1, use v0.49.0 or newer modules and matching tools. On R5, automatic restarts are available from v0.48.0. With v0.47.0 on R5, use the power switch.

At the bottom of the Setup Menu, set **Developer mode** to ON and press OK. The switch defaults to OFF and is saved on the startup card. Connect one Z 7II over MTP/PTP.

Starting with v0.49.0, the menu item and submenu title update as soon as you change the camera language. They read **开发者模式** in Simplified Chinese, **開發者模式** in Traditional Chinese and **Developer mode** in all other languages. In v0.47.0 and v0.48.0, the label is always **开发者模式**.

### Manage stable modules in ztools

For initial setup, copy all four BIN files from v0.49.0 to the root of the startup card. Windows builds of ztools v0.4.0 and later include USB support in `ztools.exe`. Finish any USB tasks in the developer tools before connecting from ztools. The app accesses the camera independently. [Download ztools](https://github.com/JKWTCN/ztools/releases/latest)

1. Enable **Developer mode**, connect one Z 7II over USB and open **Camera USB Modules**. Check the startup card, running version, and the version, file sizes and missing files on cards A (CFexpress/XQD) and B (SD).
2. Update from GitHub, a local ZIP or a folder containing all four BIN files. The camera writes the paired modules to `Z72DEV` on the startup card, verifies the copy and restarts. Keep power and USB connected until ztools verifies both processors.
3. Confirm **Uninstall Modules** to remove the stable package and the root files `Z72MAIN.BIN` and `Z72SMAIN.BIN`. The camera retains `Z72APP.BIN`, `Z72SLV.BIN` and the Developer mode setting. Reconnect over USB to reinstall from the same page.

After an interruption, reconnect and refresh the status. Choose **Finish Pending Change** if prompted. USB installation and removal store the module selection in `USBREL.CFG` on the startup card. Use ztools for subsequent changes. The slot selected under **Camera Card Files** applies only to file operations. [Manage both cards](usb-files.md#manage-both-cards-in-ztools)

### Command-line tools

Use Python 3.12 from the repository root. Windows can use `comtypes` with the built-in MTP driver for trial commands. Linux uses PyUSB. With WSL, make sure the device reconnects to the same environment after each restart. The `status`, `preview` and `capture` commands use PyUSB. The last two also require gphoto2.

1. Put the main and secondary feature images from the same build in a candidate directory as `Z72APP.BIN` and `Z72SLV.BIN`. Keep the four-file installation directory separate. Stop shooting and transfers, wait for the card light to go out and release the shutter button. Leave the power switch ON and keep USB connected.
2. Run `python3 -B tools/z72_dev.py boot-status`, then `python3 -B tools/z72_dev.py deploy artifacts/candidate`. The tool selects the startup card. The camera reads back the upload, checks CRC32 and saves the pair under `Z72DEV`. The tool queues a single trial, restarts the camera, reconnects and checks the card, package ID and both E6 modules. It preserves an existing queue.
3. **Switch directly from trial A to trial B with one restart.** While A is running, deploy B or select a staged B with `activate PACKAGE_ID` and run `restart`. The camera skips the stable pair. This was verified on a Z 7II. Releasing USB leaves the active pair running.
4. When finished, check that `queued` is empty and run `python3 -B tools/z72_dev.py restart` to return to the stable pair. If a trial is queued, `restart` boots that trial instead. Use `rollback` to cancel a queued trial without restarting.

For manual staging, use `stage` with `--card cfb` for A or `--card sd` for B. Use `activate PACKAGE_ID` to select the uploaded pair or a previously staged one. Run `restart` or cycle the power switch and use `wait-boot PACKAGE_ID` or `wait-boot stable` to verify startup.

If the camera is busy, has a scheduled wake-up or times out, check `boot-status` before retrying. The loader consumes the trial selection before entering the candidate. If the trial hangs and USB becomes unavailable, wait for the card light to go out and cycle the power switch. [Dual E6 GDB checkpoint guide](../tools/usb_gdb/README.md)

### Agent USB developer mode debugging skill

The v0.49.0 source tree includes the [`$z72-dev` skill](../.agents/skills/z72-dev/SKILL.md). Open the repository in a coding agent that supports repository skills and enable Developer mode on the camera. Keep USB connected and the power switch ON. The trial requires no manual power cycle.

> $z72-dev Run a fully automatic trial of artifacts/candidate, download diagnostics to artifacts/trial-01 and return to the stable pair.

You can also run either command directly from the repository root. Use `--deploy` for a new feature pair or `--package` for an eight-digit trial ID already on the startup card. Replace the sample ID and paths with your own.

```sh
python3 -B .agents/skills/z72-dev/scripts/trial.py --deploy artifacts/candidate --logs artifacts/trial-01
python3 -B .agents/skills/z72-dev/scripts/trial.py --package A8FBB084 --logs artifacts/trial-02
```

One USB reservation covers switching, reconnection, verification of both E6 processors, measurement and automatic return to stable. The first restart is skipped when the target is already running. The final target is always the stable pair, even if you started in another trial. To leave the trial running, use `usb-run` below.

`--logs` downloads to a new PC directory and requires the trial's [USB diagnostics service](usb-files.md#english). Replace `--logs DIR` with `-- python3 -B measure.py` for a custom foreground measurement. A failed measurement still allows a safe return. Check for `measurement_exit` of 0 and an `after_return` record with both processors ready and empty `queued`, `trial` and `running` fields. A changed card, active trial or pending selection blocks the return. After a timeout, check `boot-status` before retrying.

### USB diagnostics and card files

Use `log` to read or export diagnostics and E6 exception records. Use `file` to browse, download or follow files and directories on either card. [Commands and requirements](usb-files.md#english)

### Sharing USB between tasks

Starting with v0.48.0, the tools queue camera operations in arrival order. Run `python3 -B tools/z72_dev.py usb-status` to see the owner, process, conversation ID if available, phase, last activity and queue without opening the camera. The separate `boot-status` command joins the queue to read the camera's pending trial and active pair.

Use `usb-run` to keep the check and measurement together. Replace `PACKAGE_ID` with the eight-digit hexadecimal ID and `measure.py` with your foreground script.

```sh
python3 -B tools/z72_dev.py usb-run --task measure --expect PACKAGE_ID -- python3 -B measure.py
python3 -B tools/z72_dev.py usb-run --task measure --expect PACKAGE_ID --restore -- python3 -B measure.py
python3 -B tools/z72_dev.py usb-run --task measure --deploy artifacts/candidate -- python3 -B measure.py
```

- `--expect` requires the specified ID or `stable`, an empty trial queue and both processors ready. Add `--restore` only if you allow a restart to select a previously staged ID. A matching active pair needs no restart.
- `--deploy` reserves USB through deployment, reconnection and measurement. Use `usb-run -- command args` for a foreground tool without checking the pair. Run offline analysis after the command exits and releases USB.
- Windows working directories under one account share `%LOCALAPPDATA%\Z72\usb`. WSL has a separate Linux queue. When mixing environments, launch the WSL operation from Windows under `usb-run`, including usbipd attach and detach. Other applications can still access the device outside the queue.
- The default queue timeout is 180 seconds. After 60 seconds without reported activity, `stalled` is advisory. External commands may still be transferring data. A timeout never preempts the owner. Process exit releases the lock and the next query or request clears stale entries.
