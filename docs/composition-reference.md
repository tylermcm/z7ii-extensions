# 构图辅助

在 Nikon Z 7II C 1.70 的照片模式后屏实时取景中叠加参考图片。可调整不透明度，便于对齐主体和画面边缘。拍下的 JPG 和 NEF 保留原始画面。

1. 从相机的[浏览器相册](browser-gallery.md#上传构图参考图)编辑 JPG 或 PNG，并保存到 1 至 6 号槽位。也可打开[离线转换工具](../releases/composition_reference.html)，下载 `Z72REF1.RFG` 至 `Z72REF6.RFG` 中的任一文件，放到加载模块的卡根目录。
2. 在照片拍摄菜单底部的「静音拍摄」之后找到「构图辅助」，打开「参考图片」。有图的槽位直接显示缩略图。用方向键移动后按 OK，或触摸缩略图选定。空槽位留空。
3. 在「照片拍摄菜单 → 构图辅助 → 不透明度」选择 10%～100%、每 10% 一档，另保留 25% 和 75%，共十二档，默认为 50%。列表可滚动，进入时聚焦当前档位；PNG 自带透明度与所选不透明度相乘，透明区域保留。
4. 在照片模式的「自定义设定菜单 → f2 自定义控制」下选择 Fn1、Fn2、AF-ON、辅助选择器中央、录像键、播放键、释放模式键、删除键、四个方向按钮或 OK，进入「构图辅助」，选择「按一下切换」或「按住显示」。回到后屏取景后使用该按键。

构图辅助同一时间绑定一个按键，分配会替换该按键的原厂功能或 AF 区域快捷切换。选择「无」、新增键的「原厂功能」或其他功能即可取消分配。从 v0.35.0 起，`REFDEV.CFG` 中的参考图片槽位、不透明度和开机开关可随 U 档恢复。f2 快捷键是全局设置，修改后保存在顶层配置目录的 `REFKEY.CFG`。升级时会沿用以前的按键分配。 [U 档扩展设置](user-settings.md)

「构图辅助 → 开机自动开启」使用原厂 ON/OFF 子菜单，默认 OFF。设为 ON 并确认保存后，每次开机进入照片后屏取景时自动显示所选参考图，无需绑定快捷键；本次开启后返回取景也会显示一次。之后可用快捷键隐藏。进入子菜单直接返回或取消不修改设置，保存失败保留原状态。

进入菜单、回放、视频或放大取景时取消显示。v0.40.0 起，照片取景自动切到 EVF 时暂时隐藏参考图，切回 LCD 后恢复切换前的显示状态。使用「按住显示」时，在 EVF 期间松手也会取消显示。

首次保存设置时，模块会在 FAT32 卡上创建 `Z72EXT/`，在 exFAT 卡上创建 `EXTENSIONS/`。参考图片文件仍放在模块加载卡根目录。

## English

See the [camera screenshots](#v010-preview33) for the six-slot picker and live-view overlay.

Show a reference image over photo live view on the rear screen of the Nikon Z 7II running C 1.70. Adjust its opacity to align the subject or frame edges. The camera saves its original JPG and NEF images.

1. Edit a JPG or PNG in the [browser gallery](browser-gallery.md#english) and save it to slot 1–6. You can also use the [offline converter](../releases/composition_reference.html) to download a `Z72REFn.RFG` file and place it at the root of the card that loads the module.
2. At the bottom of the Photo Shooting Menu, scroll past **Silent photography** to **Composition reference** and open **Reference image**. Use the direction buttons and **OK**, or tap a thumbnail. Empty slots are left blank.
3. Under **Composition reference → Opacity**, choose from twelve levels: 10% to 100% in 10% steps, plus 25% and 75%. The default is 50%. The list scrolls and focuses the saved level. The selected opacity multiplies the PNG's own alpha, preserving transparent areas.
4. In photo mode, open **Custom Settings Menu → f2 Custom controls**. Choose Fn1, Fn2, AF-ON, the sub-selector center, the movie-record button, the playback, release mode, or delete button, one of the four multi-selector directions, or OK. Select **Composition reference**, then **Press to toggle** or **Show while held**. Use the chosen button in rear-screen live view.

The reference shortcut uses one button at a time and replaces that button's native function or AF-area shortcut. Choose **None**, **Default function** for an added button, or another assignment to clear the shortcut. Starting with v0.35.0, the reference slot, opacity, and startup switch in `REFDEV.CFG` can follow U modes. The f2 shortcut is global. Changes are saved to `REFKEY.CFG` in the top-level settings folder, and existing assignments carry over. [U-mode extension settings](user-settings.md#english)

**Composition reference → Enable at startup** uses the native ON/OFF submenu and defaults to OFF. After saving ON, the selected reference appears once on each startup when photo live view is ready on the rear screen, even without a shortcut. Enabling the option also shows it once on return to live view. You can hide it with the shortcut. Canceling or a failed save preserves the setting.

Opening a menu, entering playback or movie mode, or magnifying live view dismisses the reference. Starting with v0.40.0, the reference is hidden while the eye sensor selects the EVF and resumes its previous visibility on the rear monitor. In **Show while held** mode, releasing the button during EVF use dismisses the reference.

On the first save, the camera creates `Z72EXT/` on FAT32 or `EXTENSIONS/` on exFAT. Reference image files still go in the root of the module card.

Browser editing and upload, camera thumbnails, and the live-view overlay passed camera testing.

## 版本更新 / Version history

### v0.40.0

- 修复眼感应器切回 LCD 后参考图消失，以及和水平仪同屏时出现中央方框的问题。已通过 Z 7 II 实机验证。 [水平仪样式](virtual-horizon.md#v0400)
- Fixed the reference disappearing when the eye sensor switches back to the rear monitor and the central rectangle that appeared with the virtual horizon enabled. Verified on a Z 7 II. [Virtual horizon](virtual-horizon.md#v0400)

### v0.38.0

- 四个方向按钮和 OK 也可分配构图辅助。 [照片 f2 按钮自定义](f2-custom-controls.md#v0380)
- Composition reference can be assigned to the four multi-selector directions and OK. [Photo f2 Custom controls](f2-custom-controls.md#v0380)

### v0.33.0

- 播放键、释放模式键和删除键也可分配构图辅助。 [照片 f2 按钮自定义](f2-custom-controls.md)
- Composition reference can now be assigned to the playback, release mode, and delete buttons. [Photo f2 Custom controls](f2-custom-controls.md#english)

### v0.28.2

- 新增「开机自动开启」，默认 OFF。开启后每次开机自动在照片后屏取景中显示所选参考图，无需绑定快捷键，仍可手动隐藏。设置独立保存在 `EXTENSIONS/REFBOOT.CFG`。
- 不透明度由五档细化为十二档：10%～100%、每 10% 一档，另保留 25% 和 75%。列表支持滚动并聚焦当前档位，旧配置保持原效果，PNG 透明区域继续保留。两项功能均已通过实机验证。
- Added **Enable at startup**, defaulting to OFF. The selected reference appears automatically in photo rear-screen live view on each startup without assigning a shortcut, and can still be hidden manually. The switch is saved separately in `EXTENSIONS/REFBOOT.CFG`.
- Expanded opacity from five to twelve levels: 10% to 100% in 10% steps, plus 25% and 75%. The list scrolls and focuses the saved level. Existing settings retain their original effect, and PNG transparency is preserved. Both features passed on-camera testing.

### v0.1.0-preview.43

- 离线 RFG 转换工具移到共用发布目录，下载链接随模块更新继续可用。
- Moved the offline RFG converter to the shared release directory, giving it a stable download link across module updates.

### v0.1.0-preview.33

- 首次在组合包中加入构图辅助。参考图片页以三列两行显示六个槽位，进入后可直接预览并选图。
- 照片模式的 f2 自定义控制支持绑定构图辅助，可按一下切换或按住显示。取景叠加可选 10%、25%、50%、75% 或 100% 不透明度。
- 浏览器相册可编辑并上传参考图，发布包也提供离线 RFG 转换工具。手机端界面见[浏览器相册实机截图](browser-gallery.md#v010-preview33)。
- Added a six-slot camera thumbnail picker, rear-screen live-view overlay with five opacity levels, and f2 shortcuts for press-to-toggle or hold-to-show. Reference images can be uploaded from the browser gallery or converted to RFG offline.

**相机六格缩略图**

![参考图片页显示 1 至 3 号槽位的缩略图，4 至 6 号为空 / Camera reference picker showing thumbnails in slots 1–3 and empty slots 4–6](images/z7ii-composition-reference-thumbnails.jpg)

**后屏取景叠加**

![相机后屏取景叠加所选参考图，直方图与拍摄信息同时显示 / Selected reference image over rear-screen live view with the histogram and shooting information visible](images/z7ii-composition-reference-live-view.jpg)

浏览器编辑上传、机内缩略图和取景叠加已通过实机验证。
