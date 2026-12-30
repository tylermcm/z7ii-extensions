# 连拍分组回放 / Burst playback

[English](#english)

从 v0.38.0 起，用机身快门连拍后，按播放键，再按 **W** 进入缩略图列表。同一次全按拍摄的照片自动折叠成一组。四张和九张视图用首张作封面，封面左侧的叠片图标和数字表示组内张数，例如 `006` 表示 6 张。单拍仍单独显示。

下图中，第二行左侧的黄色选框选中了一组 6 张连拍。按 **OK** 即可查看组内照片。

![Z 7II 九张缩略图视图，黄色选框内的叠片图标旁标有 006](images/burst-playback/grid.png)

## 开启或关闭分组

从 v0.47.0 起，打开 **设定菜单 → 操作改进 → 连拍分组回放**，选择 **ON** 或 **OFF**。默认 ON。关闭后逐张播放，重新开启可继续使用已有分组。

开关保存在实际加载模块的卡上，重启后恢复上次设置。exFAT 卡使用 `EXTENSIONS/BURSTDEV.CFG`，FAT32 卡使用 `Z72EXT/BURSTDEV.CFG`。

## 查看照片

选中封面按 **OK** 进入全屏，即可逐张查看。在组内任意一张都可以按 **X** 放大、按 **W** 缩小。全屏未放大时按 **W** 返回缩略图，焦点回到该组封面。

从全屏进入四宫格时，模块用原厂目录总数和当前文件夹的连拍索引计算缩略图总数。照片较多的文件夹也能更快打开四宫格。

| 操作 | 效果 |
| --- | --- |
| 缩略图中拨动副选择器（摇杆） | 移动选框 |
| 全屏时左右拨动副选择器 | 切到上一组或下一组的首张，途中遇到单拍会停留 |
| 全屏时上下拨动副选择器 | 向上看组内上一张，向下看下一张，到组首或组尾停住 |
| 全屏时按多重选择器左右键 | 按原厂顺序逐张翻看，可跨组 |

开启[筛选的播放](filtered-playback.md)后会暂停分组，逐张显示符合条件的照片。关闭筛选后，连拍分组开关为 ON 时恢复分组。

## 删除组内未保护的照片

从 v0.39.2 起，先在单张回放中保护想保留的照片，再回到四宫格或九宫格，选中该组封面。按一次机身垃圾桶键查看待删和保留的张数，再按一次确认删除，或按播放键取消。全屏回放仍可用垃圾桶键删除单张。

下图选中的连拍组有 6 张。确认后会删除 5 张，保留已保护的 1 张。

![四宫格中的连拍删除确认框显示删除 5 张、保留 1 张](images/burst-playback/delete-unprotected.png)

从 v0.39.3 起，封面受保护时也会打开组删确认框，并保留受保护的首张。新版拍摄并保存了文件校验记录的连拍组，重启后仍可批量删除未保护的照片。v0.39.2 及更早版本保存的旧组可继续浏览，用全屏单张删除或机身「播放菜单 → 删除 → 所选图像」删除这些照片。

同一卡、同一目录下同号的 RAW 和 JPEG 按一张照片处理，其中任一文件受保护时保留整对。

从 v0.47.0 起，RAW 和 JPEG 分卡记录时，新拍的连拍组可从任一卡的缩略图封面发起组删。确认框显示「双卡」，删除和保留的张数按曝光计算。任一份受保护时，两张卡上对应的文件都会保留。配对记录保存后，重启仍可双卡组删。升级前已保存的分组继续按当前回放卡删除。

## 重启后保留分组

- 相机会记录使用本功能后新拍的连拍，无法仅凭旧照片还原以前的快门操作。同一卡、同一目录下同号的 RAW 和 JPEG 只计一张。两张卡和不同目录分别分组。
- 分组索引在后台保存。拍完后等写卡灯熄灭，再留约 3 秒让索引写完，确认写卡灯不亮后再关机。重新开机直接回放即可。若连续两次全按间隔很短，上一组仍在写卡，组别可能不准。
- 索引保存在实际加载 `Z72APP.BIN` 的卡上。`EXTENSIONS/BURST.IDX` 和 `EXTENSIONS/BURST.BAK` 轮流保存，开机读取最新的有效记录。备份时请同时保留两个文件。若机身不支持长目录名，目录为 `Z72EXT`。加载卡不可写时，不会转到另一张卡保存。
- 索引最多保留近期 2048 条照片登记，单拍也占记录。超过容量时淘汰最早的记录，并略过容量边界上不完整的组。
- 从 v0.48.0 起，同一卡槽、同一文件夹内重用文件编号时，分组以最新确认的拍摄记录为准。无需删除 `BURST.IDX` 或 `BURST.BAK`。如果在电脑上删除照片或更换存储卡，模块没有收到相应的删除或新拍记录，组内张数或封面仍可能不准确。

## English

Starting with v0.38.0, press playback and then **W** to see each burst as a single thumbnail. Photos taken during one continuous shutter press form a group. In the four- and nine-image grids, the first shot represents the burst. A stack icon and count on the left of the cover show how many photos it contains. For example, `006` means six shots. Single shots remain separate.

In the [camera screenshot](images/burst-playback/grid.png), the yellow selection on the left of the second row marks a six-shot burst.

### Turn grouping on or off

Starting with v0.47.0, open **Setup Menu → Operation improvements → Burst playback** and select **On** or **Off**. The default is On. Turn grouping off to browse photos individually, and back on to use the saved groups.

The card that loaded the module stores the setting in `EXTENSIONS/BURSTDEV.CFG` on exFAT or `Z72EXT/BURSTDEV.CFG` on FAT32. The camera restores it after restarting.

### Browse photos

Select a cover and press **OK** to browse individual shots full frame. Press **X** to zoom in and **W** to zoom out on any shot in the burst. From the unzoomed full-frame view, press **W** to return to the burst cover in the grid.

The four-image grid opens faster in large folders by calculating the thumbnail total from the camera's folder count and the burst index for that folder.

| Control | Action |
| --- | --- |
| Sub-selector in the thumbnail grid | Move the selection |
| Sub-selector left or right in full frame | Go to the first shot of the previous or next burst, stopping at intervening single shots |
| Sub-selector up or down in full frame | Go to the previous or next shot within the burst, stopping at either end |
| Multi-selector left or right in full frame | Browse one photo at a time across bursts |

[Filtered playback](filtered-playback.md) temporarily disables grouping so every matching photo remains visible. When filtering is off, grouping resumes if **Burst playback** is On.

### Delete unprotected photos in a burst

Starting with v0.39.2, protect the shots you want to keep in full-frame playback. Return to the four- or nine-image grid and select the burst cover. Press the camera's delete button once to see how many shots will be deleted and kept. Press delete again to confirm, or press playback to cancel. In full-frame playback, the delete button still acts on a single photo.

The confirmation for this six-shot burst shows five photos to delete and one protected photo to keep. [Camera screenshot](images/burst-playback/delete-unprotected.png)

Starting with v0.39.3, a burst with a protected cover opens the group confirmation and keeps the protected first shot. New bursts with saved file verification records support batch deletion after a restart. Groups saved by v0.39.2 or earlier remain browsable. To remove photos from those groups, use single-photo deletion in full-frame playback or select the photos under **Playback Menu → Delete → Selected**.

A RAW and JPEG pair with the same number in the same folder on the same card counts as one photo. Protecting either file keeps both.

Starting with v0.47.0, when RAW and JPEG are recorded to separate cards, you can start group deletion from either card's burst cover for newly captured bursts. The confirmation shows **Both cards** and counts exposures. Protecting either file keeps both. Group deletion across both cards works after a restart once the pairing has been saved. Groups saved before the update are still deleted from the current playback card.

### Keep groups across restarts

- The module records new bursts taken with the camera shutter button. It cannot reconstruct earlier bursts from existing files. A RAW and JPEG pair with the same number in the same folder on the same card counts once. Cards and folders are grouped separately.
- The index saves in the background. Allow about three seconds after the card access lamp goes out, then check that it is off before switching the camera off. Open playback after restarting to see the saved groups. Starting another burst while the previous one is still being written can affect grouping.
- The card that loaded `Z72APP.BIN` stores alternating copies in `EXTENSIONS/BURST.IDX` and `EXTENSIONS/BURST.BAK`. The newest valid copy is loaded at startup. Keep both files together when backing up. Cameras that reject long directory names use `Z72EXT`. If the module card is not writable, the camera does not save the index to a different card.
- The index holds up to 2,048 recent photo records, including single shots. Older records expire, and a burst cut by the limit is omitted.
- Starting with v0.48.0, when a file number is reused in the same folder and card slot, the latest confirmed shot determines its group. You can keep `BURST.IDX` and `BURST.BAK`. If you delete photos on a computer or swap cards, covers and counts can still be inaccurate when the module has no record of the change.

## 版本更新 / Version history

### v0.48.0

修复文件编号重用后，新拍的单张照片被误归入旧连拍组的问题。切换缩略图时，模块只核对当前文件夹首尾编号范围内需要折叠的照片，避免因逐个查询范围外的旧编号而长时间黑屏。已通过 Z 7II 实机验证。

Fixed an issue where new single shots appeared in an older burst after file numbers were reused. When switching thumbnail views, the camera now skips burst records outside the folder’s first and last file numbers. This avoids a long black screen while the camera checks obsolete records. Verified on a Z 7II.

### v0.47.0

「操作改进」新增[连拍分组回放开关](#开启或关闭分组)，默认 ON。v0.47.0 的列表共九项，一次显示八行，已通过 Z 7 II 实机验证。现在的列表有六项，无需滚动。

[Burst playback](#turn-grouping-on-or-off) is now an On/Off switch under **Operation improvements**. The v0.47.0 list has nine rows, shows eight at a time, and was verified on a Z 7 II. The list now has six rows and needs no scrolling.

<details>
<summary>首轮实机测试截图 / Initial camera test screenshot</summary>

![首轮测试中连拍分组回放显示为 ON，操作改进列表出现错位 / Burst playback set to On in the initial test, with the list misaligned](images/burst-playback/operation-improvements-initial-test.png)

这张截图记录了首轮测试中菜单错位和滚动条缺失的问题。修正后的布局已通过实机复测。

This screenshot shows the misaligned menu and missing scrollbar from the initial test. The corrected layout passed camera testing.

</details>

在拍摄后自动回放或全屏回放中删除一张照片后，缩略图会刷新连拍组的张数。组内只剩一张时，缩略图显示普通照片编号。已在 Z 7 II 上用低速连拍 4 张/秒、RAW 实机复测自动回放。升级前残留的旧计数可能仍会显示。

Deleting a photo during automatic image review or full-frame playback now updates the burst count in the thumbnail grid. When one photo remains, its thumbnail shows the regular file number. Automatic image review was verified on a Z 7 II using RAW and Continuous L at 4 fps. Stale counts saved before the update may still appear.

双卡分格式记录的连拍组可一次删除两张卡上的配对文件。已通过 Z 7 II 实机验证。 [双卡组删说明](#删除组内未保护的照片)

With RAW and JPEG recorded to separate cards, one group deletion handles both files in each pair. Verified on a Z 7 II. [Group deletion instructions](#delete-unprotected-photos-in-a-burst)

### v0.39.3

- 修复首张受保护时无法打开组删确认框的问题。纯 JPEG 或纯 RAW 连拍可正确核对实际文件，新拍分组保存校验记录后，重启仍可批量删除未保护的照片。
- Fixed batch deletion being blocked when the burst cover is protected. File verification handles JPEG-only and RAW-only bursts, and new bursts with saved verification records can still be batch-deleted after a restart.

### v0.39.2

- 四宫格和九宫格支持批量删除所选连拍组内未保护的照片。确认框显示待删和保留张数。
- 从单张按 **W** 返回缩略图，以及在缩略图中滚动时，减少对连拍分组的重复计数。
- The four- and nine-image grids can delete the unprotected photos in a selected burst. The confirmation shows how many shots will be deleted and kept.
- Reduced repeated burst counts when pressing **W** to return from full-frame playback and when scrolling the thumbnail grid.

### v0.39.0

- 全屏回放时按 **W** 可更快进入四宫格。连拍组内任意一张照片都可放大和缩小。
- Pressing **W** in full-frame playback opens the four-image grid faster. You can now zoom in and out on any shot in a burst.

### v0.38.0

- 新增连拍分组回放。缩略图用首张照片和张数代表整组。全屏回放时，左右拨动副选择器可切换分组，上下拨动可逐张查看组内照片。
- Added burst playback. Each burst appears as one thumbnail showing the first shot and the shot count. In full-frame playback, tilt the sub-selector left or right to change groups and up or down to browse shots within a group.
- 分组索引保存在加载模块的卡上，重启后自动恢复已保存的分组。
- The camera saves the group index on the module card and restores saved groups at startup.
