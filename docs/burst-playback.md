# 连拍分组回放 / Burst playback

[English](#english)

从 v0.38.0 起，用机身快门连拍后，按播放键，再按 **W** 进入缩略图列表。同一次全按拍摄的照片自动折叠成一组。四张和九张视图用首张作封面，封面左侧的叠片图标和数字表示组内张数，例如 `006` 表示 6 张。单拍仍单独显示。

下图中，第二行左侧的黄色选框选中了一组 6 张连拍。按 **OK** 即可查看组内照片。

![Z 7II 九张缩略图视图，黄色选框内的叠片图标旁标有 006](images/burst-playback/grid.png)

## 查看照片

选中封面按 **OK** 进入全屏，即可逐张查看。在组内任意一张都可以按 **X** 放大、按 **W** 缩小。全屏未放大时按 **W** 返回缩略图，焦点回到该组封面。

从全屏进入四宫格时，模块用原厂目录总数和当前文件夹的连拍索引计算缩略图总数。照片较多的文件夹也能更快打开四宫格。

| 操作 | 效果 |
| --- | --- |
| 缩略图中拨动副选择器（摇杆） | 移动选框 |
| 全屏时左右拨动副选择器 | 切到上一组或下一组的首张，途中遇到单拍会停留 |
| 全屏时上下拨动副选择器 | 向上看组内上一张，向下看下一张，到组首或组尾停住 |
| 全屏时按多重选择器左右键 | 按原厂顺序逐张翻看，可跨组 |

开启[筛选的播放](filtered-playback.md)后会暂停分组，逐张显示符合条件的照片。关闭筛选即可恢复分组。

## 删除组内未保护的照片

从 v0.39.2 起，先在单张回放中保护想保留的照片，再回到四宫格或九宫格，选中该组封面。按一次机身垃圾桶键查看待删和保留的张数，再按一次确认删除，或按播放键取消。全屏回放仍可用垃圾桶键删除单张。

下图选中的连拍组有 6 张。确认后会删除 5 张，保留已保护的 1 张。

![四宫格中的连拍删除确认框显示删除 5 张、保留 1 张](images/burst-playback/delete-unprotected.png)

从 v0.39.3 起，封面受保护时也会打开组删确认框，并保留受保护的首张。新版拍摄并保存了文件校验记录的连拍组，重启后仍可批量删除未保护的照片。v0.39.2 及更早版本保存的旧组可继续浏览，用全屏单张删除或机身「播放菜单 → 删除 → 所选图像」删除这些照片。

同一卡、同一目录下同号的 RAW 和 JPEG 按一张照片处理，其中任一文件受保护时保留整对。

## 重启后保留分组

- 相机会记录使用本功能后新拍的连拍，无法仅凭旧照片还原以前的快门操作。同一卡、同一目录下同号的 RAW 和 JPEG 只计一张。两张卡和不同目录分别分组。
- 分组索引在后台保存。拍完后等写卡灯熄灭，再留约 3 秒让索引写完，确认写卡灯不亮后再关机。重新开机直接回放即可。若连续两次全按间隔很短，上一组仍在写卡，组别可能不准。
- 索引保存在实际加载 `Z72APP.BIN` 的卡上。`EXTENSIONS/BURST.IDX` 和 `EXTENSIONS/BURST.BAK` 轮流保存，开机读取最新的有效记录。备份时请同时保留两个文件。若机身不支持长目录名，目录为 `Z72EXT`。加载卡不可写时，不会转到另一张卡保存。
- 索引最多保留近期 2048 条照片登记，单拍也占记录。超过容量时淘汰最早的记录，并略过容量边界上不完整的组。卡槽、文件夹和文件编号用于匹配照片。删除照片、换卡或重用文件编号后，组内张数或封面可能不准确。

## English

Starting with v0.38.0, press playback and then **W** to see each burst as a single thumbnail. Photos taken during one continuous shutter press form a group. In the four- and nine-image grids, the first shot represents the burst. A stack icon and count on the left of the cover show how many photos it contains. For example, `006` means six shots. Single shots remain separate.

In the [camera screenshot](images/burst-playback/grid.png), the yellow selection on the left of the second row marks a six-shot burst.

### Browse photos

Select a cover and press **OK** to browse individual shots full frame. Press **X** to zoom in and **W** to zoom out on any shot in the burst. From the unzoomed full-frame view, press **W** to return to the burst cover in the grid.

The four-image grid opens faster in large folders by calculating the thumbnail total from the camera's folder count and the burst index for that folder.

| Control | Action |
| --- | --- |
| Sub-selector in the thumbnail grid | Move the selection |
| Sub-selector left or right in full frame | Go to the first shot of the previous or next burst, stopping at intervening single shots |
| Sub-selector up or down in full frame | Go to the previous or next shot within the burst, stopping at either end |
| Multi-selector left or right in full frame | Browse one photo at a time across bursts |

[Filtered playback](filtered-playback.md) temporarily disables grouping so every matching photo remains visible. Turn filtering off to restore groups.

### Delete unprotected photos in a burst

Starting with v0.39.2, protect the shots you want to keep in full-frame playback. Return to the four- or nine-image grid and select the burst cover. Press the camera's delete button once to see how many shots will be deleted and kept. Press delete again to confirm, or press playback to cancel. In full-frame playback, the delete button still acts on a single photo.

The confirmation for this six-shot burst shows five photos to delete and one protected photo to keep. [Camera screenshot](images/burst-playback/delete-unprotected.png)

Starting with v0.39.3, a burst with a protected cover opens the group confirmation and keeps the protected first shot. New bursts with saved file verification records support batch deletion after a restart. Groups saved by v0.39.2 or earlier remain browsable. To remove photos from those groups, use single-photo deletion in full-frame playback or select the photos under **Playback Menu → Delete → Selected**.

A RAW and JPEG pair with the same number in the same folder on the same card counts as one photo. Protecting either file keeps both.

### Keep groups across restarts

- The module records new bursts taken with the camera shutter button. It cannot reconstruct earlier bursts from existing files. A RAW and JPEG pair with the same number in the same folder on the same card counts once. Cards and folders are grouped separately.
- The index saves in the background. Allow about three seconds after the card access lamp goes out, then check that it is off before switching the camera off. Open playback after restarting to see the saved groups. Starting another burst while the previous one is still being written can affect grouping.
- The card that loaded `Z72APP.BIN` stores alternating copies in `EXTENSIONS/BURST.IDX` and `EXTENSIONS/BURST.BAK`. The newest valid copy is loaded at startup. Keep both files together when backing up. Cameras that reject long directory names use `Z72EXT`. If the module card is not writable, the camera does not save the index to a different card.
- The index holds up to 2,048 recent photo records, including single shots. Older records expire, and a burst cut by the limit is omitted. Matching uses the card slot, folder and file number. Deleting photos, swapping cards or reusing numbers can affect covers and counts.

## 版本更新 / Version history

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
