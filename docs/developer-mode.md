# 开发者模式

适用于安装 `1.70-r5` 宿主的 Nikon Z 7II。使用 v0.48.0 或更新的整套卡载模块和配套电脑工具，即可通过 USB 自动重启。v0.47.0 仍可手动重启试用。首次使用时，在设定菜单最下面将「开发者模式」从 OFF 改为 ON，按 OK 保存到启动卡，再用 MTP/PTP 连接电脑。

从仓库根目录运行命令。Windows 使用 Python 3.12 和 `comtypes`，通过系统 MTP 驱动控制试启动，以下示例可将 `python3` 换成 `python`。Linux 使用 PyUSB。使用 WSL 时，确保重启后 USB 设备能重新接入同一环境。请只连接一台 Z 7II。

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

Use the `1.70-r5` host and a matching set of v0.48.0 or newer card modules and computer tools for automatic restarts. With v0.47.0, use the power switch. At the bottom of the Setup Menu, set **开发者模式** (Developer mode) to ON and press OK. The switch defaults to OFF and is saved on the startup card. Connect one Z 7II over MTP/PTP.

Use Python 3.12 from the repository root. Windows can use `comtypes` with the built-in MTP driver for trial commands. Linux uses PyUSB. With WSL, make sure the device reconnects to the same environment after each restart. The `status`, `preview` and `capture` commands use PyUSB. The last two also require gphoto2.

1. Put the main and secondary feature images from the same build in a candidate directory as `Z72APP.BIN` and `Z72SLV.BIN`. Keep the four-file installation directory separate. Stop shooting and transfers, wait for the card light to go out and release the shutter button. Leave the power switch ON and keep USB connected.
2. Run `python3 -B tools/z72_dev.py boot-status`, then `python3 -B tools/z72_dev.py deploy artifacts/candidate`. The tool selects the startup card. The camera reads back the upload, checks CRC32 and saves the pair under `Z72DEV`. The tool queues a single trial, restarts the camera, reconnects and checks the card, package ID and both E6 modules. It preserves an existing queue.
3. **Switch directly from trial A to trial B with one restart.** While A is running, deploy B or select a staged B with `activate PACKAGE_ID` and run `restart`. The camera skips the stable pair. This was verified on a Z 7II. Releasing USB leaves the active pair running.
4. When finished, check that `queued` is empty and run `python3 -B tools/z72_dev.py restart` to return to the stable pair. If a trial is queued, `restart` boots that trial instead. Use `rollback` to cancel a queued trial without restarting.

For manual staging, use `stage` with `--card cfb` for A or `--card sd` for B. Use `activate PACKAGE_ID` to select the uploaded pair or a previously staged one. Run `restart` or cycle the power switch and use `wait-boot PACKAGE_ID` or `wait-boot stable` to verify startup.

If the camera is busy, has a scheduled wake-up or times out, check `boot-status` before retrying. The loader consumes the trial selection before entering the candidate. If the trial hangs and USB becomes unavailable, wait for the card light to go out and cycle the power switch. [Dual E6 GDB checkpoint guide](../tools/usb_gdb/README.md)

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
