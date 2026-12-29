# 录制正计时 / Recording count-up timer

[简体中文](#简体中文) · [English](#english)

## 简体中文

在 Nikon Z 7 II 的 **视频拍摄菜单 → 录制正计时** 中选择 ON，按 OK 保存。开关默认 OFF，菜单右侧显示当前状态。

开启后，每段录像的时间栏从 `00:00` 开始显示已录时长，达到一小时后显示为 `1:00:00`。停录后恢复显示可录剩余时间。关闭开关时，普通录像显示剩余时间倒计时。[1080P25P N-Log 内录](movie-nlog.md)始终按已写入的帧数正计时，不受这个开关影响。

普通档设置保存在加载 `Z72APP.BIN` 的卡上，exFAT 卡使用 `EXTENSIONS/RECTIMER.CFG`，FAT32 卡使用 `Z72EXT/RECTIMER.CFG`。该开关也随 U1、U2 和 U3 保存和恢复。 [用户设定](user-settings.md)

## English

On the Nikon Z 7 II, open **Movie Shooting Menu → Recording count-up timer**, select ON, and press OK to save. The switch defaults to OFF and the menu row shows its current state.

When enabled, the timer shows elapsed time from `00:00` for each clip and displays `1:00:00` at one hour. It shows available recording time again when the clip ends. With the switch off, standard recording counts down. [Internal N-Log](movie-nlog.md#english) always counts up based on frames written to the card.

In regular modes the switch is saved on the card that loaded `Z72APP.BIN`, as `EXTENSIONS/RECTIMER.CFG` on exFAT cards or `Z72EXT/RECTIMER.CFG` on FAT32 cards. The setting also follows U1, U2, and U3. [User settings](user-settings.md#english)

## 实机截图 / On-camera screenshot

已通过 Z 7 II 实机验证。截图显示视频拍摄菜单中的开关处于 ON。

![Nikon Z 7 II 视频拍摄菜单中的录制正计时开关显示 ON / Recording count-up timer switched on in the Movie Shooting Menu](images/z7ii-movie-record-countup.png)
