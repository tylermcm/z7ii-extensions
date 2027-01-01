# 数码增距 / Digital teleconverter

> 已在 Z 7II 实机验证（v0.44.0 和 v0.45.0，宿主固件 r5）：后背屏和取景器放大取景，1.4x、2.0x 和关闭之间切换流畅，图标位置正确，待机后保留倍率，只拍 RAW、只拍 JPEG 和同时拍摄 RAW + JPEG 时，回放均显示裁切后的画面。宽区域对焦框大小不变也已在 v0.45.0 上验证。与 v0.46.0 合并后也已在相机上确认可以正常使用。

> Verified on a Z 7II (v0.44.0 and v0.45.0, host firmware r5): the rear screen and the viewfinder enlarge live view, switching between Off, 1.4x, and 2.0x is smooth, the icons are in the right place, the factor stays on after standby, and playback shows the cropped picture for RAW, JPEG, and RAW + JPEG. The steady size of the Wide-area AF box was also verified on v0.45.0. It also works on the camera after the merge with v0.46.0.

**照片拍摄菜单 → 数码增距**可选**关闭、1.4x、2.0x**，把照片裁切到画面中央，视角接近使用更长焦距的镜头。

- **这是裁切**，不会增加细节，也不会像光学增距镜那样损失光圈。倍率以当前「选择影像区域」为基准，因此可以与 DX 叠加。
- **JPEG** 直接按裁切后的尺寸保存。**NEF（RAW）**保留全部像素，并写入可在 Lightroom 中取消的裁切框。
- **实时取景**：后背屏和取景器直接放大显示会被记录的范围，边缘可能留有很窄的黑边。显示范围与照片相差不超过约 3%。放大显示（放大镜）和菜单中的画面不带数码增距。无法放大时，则用遮幅标出该范围，画面本身不放大。放大只影响显示，不影响照片。进入回放时，照片出现前可能短暂显示未放大的完整画面。遮幅在图像尺寸为 L 且影像区域受支持时与裁切一致。为避免影响缓存中尚未处理的照片，倍率在最后一张照片处理完约 2 秒后切换，取景和图标随之改变。请等取景改变后再拍摄。
- **状态图标**：开启后显示 **TC 1.4** 或 **TC 2.0**，表示当前生效的倍率。后背屏上位于画面左侧，取景器中位于画面上方的黑边内、电池图标右侧，切换 DISP 页面时位置不变。相机在该处显示自己的即时取景预览指示时（自定义设定 d10，原厂编号 d9），图标改到电池图标左侧。影像区域为 1:1 或 5:4 时不裁切，图标也不显示。图像尺寸为 M 或 S 时图标仍会显示，但 JPEG 不会被裁切。

| 影像区域 | 1.4x | 2.0x |
| --- | --- | --- |
| FX | 5952 × 3968（2360 万） | 4032 × 2688（1080 万） |
| 16:9 | 5952 × 3344（1990 万） | 4032 × 2264（910 万） |
| DX | 3872 × 2576（1000 万），约为 FX 的 2.1 倍 | 2720 × 1808（490 万），约为 FX 的 3 倍 |

## 按键切换

在**自定设定菜单 → f2 自定义控制**中选择 Fn1、Fn2 或其他按键，然后在「按下」中选择：

| 功能 | 按一次 | 再按一次 |
| --- | --- | --- |
| **数码增距 1.4x** | 开启 1.4x | 关闭 |
| **数码增距 2.0x** | 开启 2.0x | 关闭 |
| **数码增距 切换** | 关闭 → 1.4x → 2.0x → 关闭 | 下一档 |

「f2 自定义控制」一览中，这些功能分别显示为 **TC1.4**、**TC2.0** 和带循环箭头的 **TC**。

无需按住。1.4x 开启时按下 2.0x 键会直接切换到 2.0x，反之亦然。按键选择的倍率在相机待机后唤醒或关机再开机时都会保留，直到在菜单中另选倍率，或将模式拨盘转到 U1、U2、U3 或从这些档位转出为止。转动拨盘后恢复该档位保存的倍率。

最后一次按键约半秒后，倍率写入模块加载卡上的 `TELELAST.CFG`。正在拍摄或写入照片时，会等照片处理完约 2 秒后再写。如果在写入之前关机，或打开回放、菜单后相机直接进入待机，下次启动时使用之前的倍率。存储卡已满或被锁定时无法保留，按键仍可正常切换。「保存用户设定」保存的是菜单中选择的倍率，不包括用按键开启的倍率。

## 使用条件

- 宿主固件 `1.70-r5.1` 或 `1.70-r5`，以及同一张卡根目录下来自同一个包的 `Z72APP.BIN`、`Z72MAIN.BIN`、`Z72SLV.BIN` 和 `Z72SMAIN.BIN`。更新时请同时替换这四个文件，否则数码增距、图片裁切、3D LUT、胶片模拟和柔光都不会生效。此时菜单仍可能显示 1.4x 或 2.0x，但取景既不放大，也没有数码增距遮幅。旧宿主不显示此菜单和按键功能。
- 图像尺寸 **L**，影像区域 **FX、DX 或 16:9**。JPEG 和 NEF 的图像尺寸是两项设置，请都设为 L，否则同一张照片可能只有一个文件被裁切。选择 M 或 S 时取景仍会放大，但 JPEG 不会被裁切，保留整个画面。选择 1:1 或 5:4 时不裁切，也没有数码增距遮幅，已选的取景区域遮幅会继续显示。
- **宽区域 AF** 的对焦区域会随倍率缩小，因此对焦框在画面上保持平时的大小，框内仍是相机实际对焦的范围。这适用于宽区域 AF（S）、（L）、（C1）和（C2），包括主体识别的范围。视频的 C1 和 C2 不受影响。区域不会小于自定义宽区域的最小尺寸。微点、单点和动态区域 AF 的对焦区域不变，所以它们的对焦点会随画面放大。
- 对焦点和测光仍使用整个影像区域。放大后，会被记录范围以外的对焦点看不到，请选择画面内的对焦点。触摸对焦和触摸快门尚未跟随放大后的画面，会对焦到别的位置，请改用副选择器或多重选择器选择对焦点。
- 切换到视频模式时暂停数码增距。切回照片模式后恢复所选倍率。首次上机请验证切换后立即拍摄的照片。
- 开启时会暂时取代取景区域的画幅，关闭后恢复。
- 像素变化拍摄的机内合成始终使用完整画幅，8 张和 32 张系列的 NEF 不带裁切框。
- **机内回放**：全屏和缩略图显示的是照片内嵌的小预览。相机生成预览时，数码增距会把保留的范围放大到预览的原尺寸，因此新拍的 JPEG 和 NEF 回放时都是裁切后的画面。2.0x 的预览会稍软。只拍 RAW 时，实测每张照片因此多用约 0.4 秒。RAW + JPEG 要为两个文件各做一次。
  - NEF 图像尺寸为 L 时，放大查看会改用内嵌的全尺寸 JPEG，它也只保留裁切后的范围。当前组合保留了 [#75](https://github.com/JKWTCN/z7ii-extensions/pull/75) 的裁切 NEF 放大修复。尺寸为 M 或 S 时，放大后可能显示整个画面。
  - 回放中的对焦点标记仍按整个画面定位，可能对不上裁切后的画面。
  - 图像尺寸为 M 或 S 的 JPEG，以及此前拍摄的照片，预览保持不变。NEF 的图像尺寸为 M 或 S 时，预览可能已裁切，但 NEF 可能不带裁切框。8 张和 32 张像素变化系列的预览也可能已裁切，而 NEF 不带裁切框。
- DX 的 RAW 尺寸没有公开样片可核对。如果尺寸与预期不符，NEF 将不写入裁切框，照片本身不受影响。

菜单中的倍率保存在 `TELECONV.CFG`，按键分配保存在 `TELEKEYS.CFG`，最近用按键选择的倍率保存在 `TELELAST.CFG`。

## English

**Photo Shooting Menu → Digital teleconverter** offers **Off, 1.4x, and 2.0x**. It crops photos to the center of the frame for the angle of view of a longer lens.

- **It is a crop.** It adds no detail, and unlike an optical teleconverter it costs no light. The factor multiplies the current **Choose image area** setting, so it can be combined with DX.
- **JPEG** pictures are saved at the cropped size. **NEF (RAW)** pictures keep every pixel and carry a crop you can undo in Lightroom.
- **Live view:** The rear screen and the viewfinder show the recorded area enlarged, sometimes with a very thin black border. What you see is within about 3 percent of what the photo keeps. The magnifier and menus show the picture without the teleconverter. When enlarging is not possible, a dark frame marks the recorded area instead. Enlarging changes only the display, never the photo. When you start playback, the whole picture can show for a moment before the photo appears. At image size Large, the frame matches the recorded crop. To protect photos still being processed, the factor changes about 2 seconds after the last photo is finished. Live view and the icon change with it. Wait for that before you shoot.
- **Status icon:** **TC 1.4** or **TC 2.0** shows the factor in use. On the rear screen it appears at the left edge. In the viewfinder it is in the black bar above the picture, to the right of the battery, on every DISP page. While the camera shows its own live view preview indicator there (Custom Setting d10, Nikon's d9), the icon moves to the left of the battery. It is hidden with image area 1:1 or 5:4, where nothing is cropped. At image size M or S it still appears, although JPEGs are not cropped.

| Image area | 1.4x | 2.0x |
| --- | --- | --- |
| FX | 5952 × 3968 (23.6 MP) | 4032 × 2688 (10.8 MP) |
| 16:9 | 5952 × 3344 (19.9 MP) | 4032 × 2264 (9.1 MP) |
| DX | 3872 × 2576 (10.0 MP), about 2.1x compared with FX | 2720 × 1808 (4.9 MP), about 3x compared with FX |

### Switching with a button

In **Custom Settings Menu → f2 Custom controls**, pick Fn1, Fn2, or another button, then choose one of these under **Press**:

| Function | First press | Next press |
| --- | --- | --- |
| **Teleconverter 1.4x** | 1.4x on | Off |
| **Teleconverter 2.0x** | 2.0x on | Off |
| **Teleconverter cycle** | Off → 1.4x → 2.0x → Off | Next step |

In the f2 overview, they are shown as **TC1.4**, **TC2.0**, and **TC** with two circling arrows.

Nothing needs to be held. With 1.4x on, the 2.0x button switches straight to 2.0x, and the other way around. A factor chosen with a button stays on when the camera wakes from standby or is turned off and on again. It ends when you choose a factor in the menu, or turn the mode dial to or from U1, U2, or U3. Turning the dial brings back the factor saved for that position.

About half a second after the last press, the factor is written to `TELELAST.CFG` on the card that loaded the module. While a photo is being taken or written, this waits until about 2 seconds after it is finished. If you turn the camera off before that, or it goes to standby from playback or a menu, the next start uses the earlier factor. A full or locked card cannot keep the factor, but the buttons still work. **Save user settings** stores the factor chosen in the menu, not one switched on with a button.

### Requirements and limits

- Host firmware `1.70-r5.1` or `1.70-r5`, with `Z72APP.BIN`, `Z72MAIN.BIN`, `Z72SLV.BIN`, and `Z72SMAIN.BIN` from the same package in the root of one card. Replace all four together when updating. With mismatched files, the teleconverter, Image crop, 3D LUTs, Film simulation, and Soft glow do not take effect. The menu can still show 1.4x or 2.0x, but live view is neither enlarged nor framed. Older hosts do not show the menu item or the button functions.
- Image size **Large** with image area **FX, DX, or 16:9**. JPEG and NEF (RAW) image size are separate settings. Set both to Large, or only one file of a pair may be cropped. At size M or S live view is still enlarged, but JPEGs are not cropped and keep the whole picture. With 1:1 or 5:4 nothing is cropped and there is no teleconverter frame. A selected Viewfinder area stays visible.
- **Wide-area AF** focuses on a smaller area as the factor goes up. Its box therefore keeps its usual size on the screen and still marks exactly what the camera focuses on. This covers Wide-area AF (S), (L), (C1), and (C2), including the area for subject detection. Movie C1 and C2 are not affected. The area never gets smaller than the smallest custom size. Pinpoint, Single-point, and Dynamic-area AF keep their focus areas, so their points grow with the picture.
- Focus points and metering still cover the whole image area. With live view enlarged, points outside the recorded area cannot be seen, so choose one inside the picture. Touch AF and the touch shutter do not follow the enlarged picture yet and focus somewhere else. Choose the focus point with the sub-selector or the multi selector.
- Movie mode suspends the teleconverter. Returning to photo mode restores the selected factor. On the first camera test, check a still taken immediately after switching.
- While it is on, it replaces the Viewfinder area shape, which returns when you turn it off.
- In-camera pixel shift merges use the full image size, and NEFs from 8- and 32-shot series carry no crop.
- **Camera playback:** the full screen and thumbnail views show small previews stored in the photo. While the camera makes them, the teleconverter enlarges the part it keeps to the size of the preview, so new JPEG and NEF photos play back cropped. Previews at 2.0x look slightly soft. This added about 0.4 seconds to each RAW-only photo when measured. RAW + JPEG needs it once for each file.
  - With NEF size Large, zooming in switches to the full-size embedded JPEG, which also keeps only the cropped area. This combination includes the cropped NEF playback fix from [#75](https://github.com/JKWTCN/z7ii-extensions/pull/75). At size M or S, zooming in may show the whole picture.
  - Focus point marks in playback still refer to the whole picture and may not match the cropped one.
  - Previews do not change for JPEGs at image size M or S, or for photos taken earlier. With a NEF at size M or S, the previews can be cropped although the NEF may carry no crop. In 8- and 32-shot pixel shift series they can be cropped, too, while the NEFs never carry a crop.
- No public DX sample was available to confirm the DX RAW dimensions. If they differ from what is expected, the NEF is saved without the crop tag, and the picture itself is unaffected.

The factor from the menu is saved in `TELECONV.CFG`, the button assignments in `TELEKEYS.CFG`, and the last factor chosen with a button in `TELELAST.CFG`.

## 实机截图 / Camera screenshots

### R2 实机验收 / R2 camera test

R2 在 Z 7 II 上使用 v0.48.0 试用包验收。以下两张是 FX、AF-C、RAW + JPEG（L）的后背屏取景画面。左侧的 TC 图标显示生效倍率。2.0x 截图中央保留了相机的保存提示。

R2 was accepted on a Z 7 II using the v0.48.0 trial package. Both images show rear-screen live view in FX, AF-C and RAW + JPEG (Large). The TC icon on the left shows the active factor. The 2.0x capture includes the camera's screenshot-saved prompt.

| 1.4x | 2.0x |
| --- | --- |
| ![R2 的 1.4x 取景 / R2 live view at 1.4x](images/digital-teleconverter/r2-z72s0028.png) | ![R2 的 2.0x 取景及截图保存提示 / R2 live view at 2.0x with the screenshot-saved prompt](images/digital-teleconverter/r2-z72s0026.png) |

### 菜单和早期取景示例 / Menu and earlier live-view examples

以下为早期测试版上用[屏幕截图](screen-capture.md)功能拍下的后背屏画面。列表中可能出现该测试版的其他功能。

These rear-screen images were captured on an earlier trial build using [Screen capture](screen-capture.md). The lists may show other features from that build.

| 关闭 / Off | 1.4x | 2.0x |
| --- | --- | --- |
| ![关闭数码增距时的取景画面 / Live view with the teleconverter off](images/digital-teleconverter/live-view-off.jpg) | ![1.4x 取景画面，左侧显示 TC 1.4 / Live view at 1.4x with TC 1.4 at the left edge](images/digital-teleconverter/live-view-1.4x.jpg) | ![2.0x 取景画面，左侧显示 TC 2.0 / Live view at 2.0x with TC 2.0 at the left edge](images/digital-teleconverter/live-view-2.0x.jpg) |

| 菜单 / Menu | f2 自定义控制 / f2 Custom controls |
| --- | --- |
| ![照片拍摄菜单中的数码增距 / Digital teleconverter in the Photo Shooting Menu](images/digital-teleconverter/photo-shooting-menu.jpg) | ![Fn2 的功能列表 / Functions offered for the Fn2 button](images/digital-teleconverter/button-list.jpg) |
| ![关闭、1.4x 和 2.0x 选项 / Off, 1.4x, and 2.0x](images/digital-teleconverter/choice-page.jpg) | ![f2 一览中 Fn2 显示带循环箭头的 TC / TC with circling arrows for Fn2 in the f2 overview](images/digital-teleconverter/f2-overview.jpg) |
