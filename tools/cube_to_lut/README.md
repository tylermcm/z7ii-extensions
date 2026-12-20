# Z 7II 照片 3D LUT 转换器

Windows x64 图形工具。每份配方生成两个同名文件。相机用 `.LUT`（ISP1）近似预览，用 `.Y3D`（Y3D2、Y3D3 或 Y3D4）在 JPEG 编码前执行完整的 256³ YCbCr 查表。预览按 v0.39.0 的中性 sRGB 基底拟合。升级后建议用原始 Cube 重新导出并成对替换。

1. 打开 `cube-to-lut.exe`，选择 2–65 阶 SDR 3D `.cube`。支持 DOMAIN_MIN、DOMAIN_MAX 和 LUT_3D_INPUT_RANGE。请先在调色软件中处理 Log 转换和 1D 前置曲线。
2. 选择输出目录，按需编辑文件名。工具会为过长的名称建议短文件名。名称主体可用 1–19 个英文字母、数字、空格、短横线或下划线。已有文件不会被覆盖。
3. 点击「生成 .LUT + .Y3D」。转换固定使用原配方的 100% 强度。工具优先生成 Y3D2，差分字典超限时自动尝试 Y3D3。若 Y3D3 也超限，自动生成未压缩的 Y3D4。三种格式都逐项保留量化后的 256³ 查表结果。
4. 把两份文件一起放入加载卡根目录的 `LUT/`。使用 1.70-r5 和配套的双模块，完整关机再开机，在照片 i 菜单「设定优化校准」中选择 L01–L16。

## 模块兼容性

Y3D2 使用 5.125 MiB 表数据。Y3D3 将每个 32 字节差分模式拆成四段，在三个通道之间复用 8 字节序列，表数据最多 8.625 MiB。v0.38.0 只支持 Y3D2，v0.39.0 增加 Y3D3 和 Y3D4。

Y3D4 需要 v0.39.0 或更新的配套主、副模块。16 字节文件头沿用原配对校验规则，标识为 `Y3D4`。表数据按 Cr、Cb、Y 索引排列，Y 变化最快，每项依次保存 Y、Cb、Cr 三个输出字节，共 48 MiB。相机分块读取并在每侧展开为 64 MiB 对齐表。任一侧无法分配或校验失败时，首次加载失败。请等加载结束再拍摄。

相机使用双缓冲交叠读卡、核间搬运和展开。核间搬运优先使用域 0，设备忙或映射检查未通过时用 CPU 复制。两侧仍校验原始字节序列，主侧每次展开四个表项。用同一卡和同一份 Wave 配方在菜单确认的实机对照中，整表载入从 2.948 秒降至 2.719 秒，主侧展开和校验从 1.751 秒降至 1.409 秒。两轮均有 64 块通过域 0 搬运。

## Build on Windows

With stable Rust and the MSVC build tools installed, run `cargo build --release --locked` in this folder. Open `target/release/cube-to-lut.exe`.

Preview fitting uses the v0.39.0 neutral base. Re-export both files after upgrading. Select an SDR 3D Cube (size 2–65), choose a short ASCII name, then click **生成 .LUT + .Y3D**. Keep the preview and full JPEG lookup together in `LUT/` on the module card. Use host 1.70-r5 and matching main and slave modules. Power-cycle and select an L slot under **Photo i → Set Picture Control**. Conversion uses the original Cube at full strength. If the compact Y3D2 dictionary fills up, the converter tries a two-level Y3D3 dictionary and then falls back to uncompressed Y3D4 (48 MiB plus a 16-byte header). All three preserve every quantized entry. Y3D4 requires matching modules from v0.39.0 or later and a 64 MiB image-pool allocation on each E6. Wait for loading to complete before shooting. Y3D3 requires matching updated modules on both processors. Version 0.38.0 supports Y3D2 only.
