# 数码增距 / Digital teleconverter

> 测试中。第一个放大取景的测试版在 Z 7II 上画面异常，现已改用新方法，新方法尚未经过实机验证。 In testing. The first test version of the enlarged live view showed a broken picture on a Z 7II. It now works in another way that has not been tested on a camera yet.

**照片拍摄菜单 → 数码增距**可选**关闭、1.4x、2.0x**，把照片裁切到画面中央，视角接近使用更长焦距的镜头。

- **这是裁切**，不会增加细节，也不会像光学增距镜那样损失光圈。倍率以当前「选择影像区域」为基准，因此可以与 DX 叠加。
- **JPEG** 直接按裁切后的尺寸保存。**NEF（RAW）**保留全部像素，并写入可在 Lightroom 中取消的裁切框。
- **实时取景**：用按键开启时，后背屏和取景器直接放大显示会被记录的范围，边缘黑框以外的部分不会被记录（测试中）。从菜单开启、影像区域形状不适合放大，或放大速度跟不上取景时，则用遮幅标出该范围，画面本身不放大。放大只影响显示，不影响照片。遮幅在图像尺寸为 L 且影像区域受支持时与裁切一致。为避免影响缓存中尚未处理的照片，倍率在最后一张照片处理完约 2 秒后切换，遮幅随之改变。请等遮幅出现后再拍摄。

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

无需按住。1.4x 开启时按下 2.0x 键会直接切换到 2.0x，反之亦然。按键选择的倍率不写入存储卡，保持到关机，或将模式拨盘转到 U1、U2、U3 或从这些档位转出为止。菜单中保存的倍率会在下次开机时恢复。「保存用户设定」保存的是菜单中选择的倍率，不包括用按键开启的倍率。

> 当前测试版中，「数码增距 切换」依次为：2.0x（1 个方块）→ 1.4x（2 个方块）→ 由显示电路放大的 2.0x（3 个）和 1.4x（4 个）→ 关闭。后两档是实验，画面可能不正常。

## 使用条件

- 宿主固件 `1.70-r5`，以及同一张卡上配对的 `Z72APP.BIN` 和 `Z72SLV.BIN`。更新时请同时替换两个文件，否则数码增距、图片裁切、3D LUT、胶片模拟和柔光都不会生效。此时菜单仍可能显示 1.4x 或 2.0x，但取景中没有数码增距遮幅。旧宿主不显示此菜单和按键功能。
- 图像尺寸 **L**，影像区域 **FX、DX 或 16:9**。JPEG 和 NEF 的图像尺寸是两项设置，请都设为 L，否则同一张照片可能只有一个文件被裁切。选择 M 或 S 时遮幅仍会显示，但 JPEG 不会被裁切。选择 1:1 或 5:4 时不裁切，也没有数码增距遮幅，已选的取景区域遮幅会继续显示。
- 对焦点和测光仍使用整个影像区域。请把对焦点放在遮幅以内。
- 开启时会暂时取代[取景区域](viewfinder-area.md)的画幅，关闭后恢复。
- 像素变化拍摄的机内合成始终使用完整画幅，8 张和 32 张系列的 NEF 不带裁切框。
- 机内回放可能先显示未裁切的内嵌预览，放大后显示裁切后的 JPEG。
- DX 的 RAW 尺寸没有公开样片可核对。如果尺寸与预期不符，NEF 将不写入裁切框，照片本身不受影响。

设置保存在 `TELECONV.CFG`，按键保存在 `TELEKEYS.CFG`。

## English

**Photo Shooting Menu → Digital teleconverter** offers **Off, 1.4x, and 2.0x**. It crops photos to the center of the frame for the angle of view of a longer lens.

- **It is a crop.** It adds no detail, and unlike an optical teleconverter it costs no light. The factor multiplies the current **Choose image area** setting, so it can be combined with DX.
- **JPEG** pictures are saved at the cropped size. **NEF (RAW)** pictures keep every pixel and carry a crop you can undo in Lightroom.
- **Live view:** When you switch it on with a button, the rear screen and the viewfinder show the recorded area enlarged (in testing). Anything under the thin black border is not recorded. When it is switched on in the menu, or when enlarging is not possible or too slow for live view, a dark frame marks the recorded area instead. Enlarging changes only the display, never the photo. At image size Large, the frame matches the recorded crop. To protect photos still being processed, the factor changes about 2 seconds after the last photo is finished, and the frame changes with it. Wait for the frame before you shoot.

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

Nothing needs to be held. With 1.4x on, the 2.0x button switches straight to 2.0x, and the other way around. A factor chosen with a button is not written to the card. It lasts until the camera is turned off, or until you turn the mode dial to or from U1, U2, or U3. The factor saved in the menu returns at the next power-on. **Save user settings** stores the factor chosen in the menu, not one switched on with a button.

> In the current test version, **Teleconverter cycle** goes 2.0x (one square) → 1.4x (two squares) → 2.0x (three) and 1.4x (four) enlarged by the display itself → Off. The last two are an experiment and may look wrong.

### Requirements and limits

- Host firmware `1.70-r5`, with matching `Z72APP.BIN` and `Z72SLV.BIN` on the same card. Replace both files together when updating. With a mismatched pair, the teleconverter, Image crop, 3D LUTs, Film simulation, and Soft glow do not take effect. The menu can still show 1.4x or 2.0x, but live view shows no teleconverter frame. Older hosts do not show the menu item or the button functions.
- Image size **Large** with image area **FX, DX, or 16:9**. JPEG and NEF (RAW) image size are separate settings. Set both to Large, or only one file of a pair may be cropped. At size M or S the frame still appears, but JPEGs are not cropped. With 1:1 or 5:4 nothing is cropped and there is no teleconverter frame. A selected Viewfinder area stays visible.
- Focus points and metering still cover the whole image area. Keep the focus point inside the frame.
- While it is on, it replaces the [Viewfinder area](viewfinder-area.md#english) shape, which returns when you turn it off.
- In-camera pixel shift merges use the full image size, and NEFs from 8- and 32-shot series carry no crop.
- Camera playback may first show the uncropped embedded preview. Zoom in to see the cropped JPEG.
- No public DX sample was available to confirm the DX RAW dimensions. If they differ from what is expected, the NEF is saved without the crop tag, and the picture itself is unaffected.

Settings are saved in `TELECONV.CFG` and buttons in `TELEKEYS.CFG`.

## Tests

`tests/test_teleconverter_enlarge.py` compares each enlarged pixel with an exact reference. `tests/camera_probe/run_live_zoom.py` runs the enlarged live view on a simulated display that behaves like the one in a camera log. `tests/test_digital_teleconverter.py` runs the compiled ARM code in Unicorn: crop windows, the JPEG encoder request, the RAW crop tag, button toggles, and the live view frame. They need clang, lld, and `pip install unicorn numpy`.
