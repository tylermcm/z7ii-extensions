# 我的菜单

v0.41.0 支持在 Z 7 II 原厂「我的菜单」中收藏扩展项。从收藏列表可直接打开对应设置。原厂条目和扩展条目可混排，共用 20 个收藏位置。此功能已通过实机验证。

## 添加、排序和删除

1. 在 **我的菜单 → 添加项目** 中选择扩展项所在的菜单，例如 **照片拍摄菜单 → 3D LUT** 或 **胶片模拟**。若当前标签显示「最近的设定」，先用「选择标签」切换到「我的菜单」。
2. 选中要收藏的项目，按 OK 进入位置选择。用方向键调整位置，再按 OK 保存。退出位置选择会取消这次添加。
3. 已收藏的项目可以在 **为项目排序** 中移动，或在 **删除项目** 中勾选删除。也可以在收藏列表中选中一项，按删除键并确认。

此分支把一部分扩展项放在尼康对应的「自定义设定」位置（例如陷阱对焦、预拍摄，以及 d18 自定义照片 DISP 和 d19 自定义视频 DISP）。这些项目目前不能加入「我的菜单」；照片拍摄、视频拍摄、播放和设定菜单中的扩展项可以。遮挡后找回主体在视频拍摄菜单中也有一行，但同样不能加入。用上游模块收藏的此类项目在此分支中不会显示。 [菜单位置](native-menu-placement.md)

## 收藏保存位置

收藏和顺序保存在实际加载 `Z72APP.BIN` 的卡上。exFAT 使用 `EXTENSIONS/MYMENU.CFG`，FAT32 使用 `Z72EXT/MYMENU.CFG`。首次使用时，从机身现有的「我的菜单」读入初始列表。确认添加、排序或删除后才写卡，写入失败时保留上次保存的列表。

卡载模块在 RAM 中接入原厂菜单，收藏操作无需刷宿主或写入机身 Flash。关机后移除卡载模块，再开机会看到机身原有的收藏。模块运行期间，「选择标签」和「最近的设定」只记录在本次开机的 RAM 中。

如果之前收藏了「播放时保持 LCD 显示」「菜单中保持 LCD 显示」「优雅动画」或「释放模式自动确认」，升级后这些收藏会合并为一个[操作改进](lcd-hold.md)入口，保留最靠前的位置。

## 实机截图 / Camera screenshots

| 添加项目 / Add items | 收藏 3D LUT / 3D LUT in My Menu |
| --- | --- |
| <img src="images/my-menu/Z72S0121.png" alt="从照片拍摄菜单选择扩展项 / Extension entries under Add items in the Photo Shooting Menu" width="350"> | <img src="images/my-menu/Z72S0122.png" alt="我的菜单显示已收藏的 3D LUT / My Menu showing the 3D LUT favorite" width="350"> |

| 为项目排序 / Rank items | 排序结果 / Updated order |
| --- | --- |
| <img src="images/my-menu/Z72S0123.png" alt="在排序页面选中胶片模拟 / Film simulation selected on the Rank items screen" width="350"> | <img src="images/my-menu/Z72S0124.png" alt="胶片模拟已移到 3D LUT 上方 / Film simulation moved above 3D LUT" width="350"> |

**删除完成 / Removal complete**

<img src="images/my-menu/Z72S0125.png" alt="删除完成提示，收藏列表已清空 / Removal confirmation with an empty My Menu list" width="350">

## English

In v0.41.0, you can add extension entries to the Z 7 II’s Nikon **My Menu** and open their settings directly. Nikon and extension entries share the same 20 favorite slots. Verified on a Z 7 II.

1. Open **My Menu → Add items**, pick the source menu, and select an extension such as **3D LUT** or **Film simulation** from the Photo Shooting Menu. If the tab shows **Recent Settings**, use **Choose tab** to switch to **My Menu**.
2. Press OK, move the new item to the desired position, then press OK again to save it. Leaving the position picker cancels the addition.
3. Use **Rank items** to reorder favorites. Use **Remove items** to delete one or more favorites, or press the delete button on a highlighted favorite and confirm.

This fork keeps some extensions at Nikon's place in **Custom Settings** (for example Trap focus, Pre-capture, d18 Custom photo DISP and d19 Custom movie DISP). These cannot be added to My Menu yet; extensions in the Photo Shooting, Movie Shooting, Playback and Setup menus can. Reacquire after occlusion also has a row in the Movie Shooting Menu, but it cannot be added either. A favorite of this kind saved with upstream's module does not appear in this fork. [Menu placement](native-menu-placement.md)

The card that loaded `Z72APP.BIN` stores the favorites and their order in `EXTENSIONS/MYMENU.CFG` on exFAT or `Z72EXT/MYMENU.CFG` on FAT32. The first session starts with the camera’s existing favorites. A failed save keeps the previous list.

The module integrates the menu in RAM and saves favorite changes only to the card. The camera’s original favorites appear again after you power off, remove the module, and restart. While the module runs, **Choose tab** and **Recent Settings** are kept in RAM for the current session.

If you previously saved **Keep playback on LCD**, **Keep menus on LCD**, **Elegant animation**, or **Auto apply release mode** as favorites, the upgrade replaces them with one [Operation improvements](lcd-hold.md#english) shortcut at the first of those positions.

See the [camera screenshots](#实机截图--camera-screenshots).

## v0.42.0

修复冷启动后首次进入「我的菜单」时，收藏项偶尔显示「无法开始即时取景。请稍候。」的问题。已在 Z 7 II 上多次冷启动，确认第一次进入时收藏标题正常显示。

Fixed an issue where favorites could show “Unable to start live view. Please wait.” the first time My Menu was opened after a cold start. Verified on a Z 7 II across multiple cold starts.

在照片取景中，扩展按键也可调用「我的菜单」和「访问我的菜单中的首项」。 [照片 f2 按钮自定义](f2-custom-controls.md#v0420)

Extended buttons can open **My Menu** or **Access top item in My Menu** in photo live view. [Photo f2 Custom controls](f2-custom-controls.md#v0420)
