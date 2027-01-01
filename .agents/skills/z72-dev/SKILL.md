---
name: z72-dev
description: 操作 Nikon Z 7II 开发者模式，通过 USB 自动排队、部署或切换试用包、采集诊断或执行指定测量、自动重启并回到稳定组合。Use for Z 7II developer-mode USB trials, measurements, status and automatic return to stable.
---

# agent usb 开发者模式调试 skill

从本仓库根目录使用配套工具。下文的 `python` 代表项目指定的 Python 3.12 解释器。用当前任务授权的包和采集操作。查询状态、离线检查或只读采集时不要擅自切包、重启、曝光或写卡。

## 全自动试用

相机须已启用开发者模式并以 MTP/PTP 连接，只连接一台 Z 7II。Windows 原生 MTP 使用 `comtypes`，Linux 使用 PyUSB。自动重启要求 R5.1 搭配 v0.49.0 起的卡包，或 R5 搭配 v0.48.0 起的卡包。保持供电和 USB 连接，停止拍摄和传输。全程使用机身自动重启，无需用户操作电源开关。

1. 确定候选目录或启动卡上已有的非零八位十六进制包号。新包应为同一次构建的 `Z72APP.BIN`、`Z72SLV.BIN`，用 `python -B tools/z72_dev.py check-pair artifacts/candidate` 离线校验。不要使用含四个 BIN 的安装目录。
2. 准备好采集命令和未占用的输出路径。按任务选择下面一条命令，替换示例目录、包号和脚本。完整试用默认收尾到稳定组合，即使开始时运行的是另一试用包。用户要求停留在试用包时用下节的 `usb-run`。
3. 等待脚本完成。它只排一次队，自动选择启动卡、切包、等待 USB 重连并核验双 E6，采集结束后核对原卡、包号、双核和空队列，自动重启回稳定组合。已有目标包正在运行时跳过首次重启。从试用包 A 切到 B 只重启一次，收尾回稳定组合另需一次。

```sh
python -B .agents/skills/z72-dev/scripts/trial.py --deploy artifacts/candidate --logs artifacts/trial-01
python -B .agents/skills/z72-dev/scripts/trial.py --package A8FBB084 --logs artifacts/trial-02
python -B .agents/skills/z72-dev/scripts/trial.py --package A8FBB084 -- python -B measure.py
```

`--logs` 读取一次实时快照及可用的异常附件到新目录，要求试用包提供 v0.49.0 USB 日志服务。独立模块可用 `--` 直接启动已核对的前台测量命令。命令应在设备操作完成后退出，不要启动后台任务、持续跟踪、切包或重启。数据分析和编译放在释放 USB 后。

## 按请求单独操作

- 电脑排队情况用 `python -B tools/z72_dev.py usb-status`，不访问相机。机身启动卡、待启动包和双核状态用 `python -B tools/z72_dev.py boot-status`。直接提交就绪的操作，不轮询抢锁。
- 只在指定包上采集并保留当前状态，用 `python -B tools/z72_dev.py usb-run --expect A8FBB084 -- python -B measure.py`。稳定组合用 `--expect stable`。允许自动切到已有试用包时加 `--restore`。上传新包并留在该包时改用 `--deploy artifacts/candidate` 替代 `--expect`。
- 只回稳定组合时，先确认当前试用包就是本次目标，再用 `python -B tools/z72_dev.py usb-run --expect A8FBB084 -- python -B tools/z72_dev.py restart` 在锁内复核并重启。已在稳定组合时无需操作。`rollback` 仅取消待启动记录，不能退出正在运行的试用包。不要清除或启动别人的待启动包。
- 新版组合可单独用 `log` 和 `file` 读取用户指定的数据。用 `--download` 保存到新路径，只有要求在启动卡生成编号日志才用 `log --export`。

## 结果与异常

分别报告启动卡、实际试用包、采集退出码、结果路径和回退状态。脚本在标准错误流输出 `trial`、`measurement_exit` 和 `after_return`，标准输出留给采集程序。只有采集成功且 `after_return` 的 `queued`、`trial`、`running` 均为空、双核就绪，才报告全流程成功。采集失败时仍会在状态允许时回退，保留原失败信息。

已有待启动任务、自动重启不受支持、状态改变、USB 失联或等待超时时，停止写入和重启，先用 `usb-status` 和可用时的 `boot-status` 复核。不要强抢设备、盲目重试或改用手动关机流程。说明卡在哪一步、已保存的数据及最后确认的状态。
