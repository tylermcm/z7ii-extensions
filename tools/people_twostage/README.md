# 人物两阶段纯整数 AF 模型训练与导出工具

本目录提供 Z 7II 机内两阶段人物识别模型（`extensions/plugins/people_af/people_twostage_*`）的开源训练、数据准备与定点导出脚本，复用 `bird_twostage_conv.h` 纯 `int16` Q9 ARMv7 整数 SIMD 内核。

v0.46.0 合入 [PR #70](https://github.com/JKWTCN/z7ii-extensions/pull/70)。副 E6 的两个核心按行分担第一阶段的 10 个卷积层。只有通过初筛的候选才进入第二阶段。原厂已提供单张脸框时，独立补眼跳过框预测分支，可在主、副 E6 间动态分配。两个阶段复用 384 KiB 工作区。[机内使用说明](../../docs/enhanced-face-detection.md)

## 网络结构

- **Stage 1（`PeopleStage1S4`，23 层全幅 `96×64×4` S4 + RepDW + `p4_ctx` + 双尺度宽幅 `P3/P4` 头脸检测）**：`s4_ch=16, p3_ch=28, p4_ch=36, p6_ch=96`，在 `P3 (48×32)` 与宽幅 `P4 (24×16, [20..256])` 输出 12 通道（人头 `[0..4]`、人脸 `[5..9]`、保留 2 通道对齐 `bird_dot4`）；部署前在 CPU `float64` 下无损融合 RepDW。
- **Stage 2（`PeopleStage2Rect`，18 层单分支 `ConvNorm` `16/24/48`，禁 RepDW）**：输入经机内一致暗光增益与 `pixel_unshuffle(2)` 处理的 `48×48` ROI，含 `p2_ctx` 残差上下文与解耦双头——`fpn_1_box_dw -> head_box`（5 通道导出补零至 8 通道：目标分与矩形框精修 `[0..4]`）和 `fpn_1_eye_dw -> head_eye`（精确 8 通道：左右眼热图、宽偏移与可见性 `[5..12]`）；推理端叠加零 LUT `wide_offset + 3×3` 线性峰值重心 50/50 眼点亚像素精修。

## 目录文件说明

- `q9_ops.py`：纯 `int16` Q9 算子、RepDW 融合、BN 折叠与防溢出审计、防移位软正则、权重重排。
- `model.py`：`PeopleStage1S4`（23 层）、`PeopleStage2Rect`（18 层解耦双头）、与机内 `people.c` 逐位一致的两档暗光增益 `apply_portrait_gain_*`、零除法 `48×48` ROI 裁剪、`lin3x3_shift_q4_int` 及逐位等价整数推理器 `FixedPeopleStage1Runner` / `FixedPeopleStage2Runner`。
- `prepare.py`：基于 `WIDER_train` / `WIDER_val` / `retinaface_gt_v1.1` / `CrowdHuman`（必选）及至少一套跨域负样本（`COCO2017`、`fgvc-aircraft-2013b`、`StanfordCars`、`CUB_200_2011`）的 64-bit `dHash+pHash` 去重数据准备。
- `train_stage1.py`：Stage 1 23 层全幅 S4 宽幅双尺度 FP32 + 冻结 BN STE-QAT 训练。
- `train_stage2.py`：基于 Stage 1 定点输出与机内一致暗光增益挖掘 `48×48` ROI（55% 难负例 + 45% 随机）并训练/QAT Stage 2 18 层解耦双头矩形头框与双眼精修网络。
- `export.py`：将 Stage 1 与 Stage 2 权重导出为纯 ASCII CRLF C 头文件 `people_twostage_stage1_weights.h` 与 `people_twostage_stage2_weights.h`（强制检查全层 `weight_shift ≥ 11` 与 32-bit 累加器 `< 100%`，并自动将 Stage 2 的 5 通道框头补零对齐至 8 通道）。

## 复现与导出步骤

在仓库根目录运行（Python 3.12、PyTorch、NumPy、OpenCV）：

```powershell
$python = 'python'
$dataset = 'path/to/datasets'
$run = 'artifacts/people-twostage'

# 1. 准备去重数据集
& $python -B tools/people_twostage/prepare.py --dataset-root $dataset --out-dir "$run/data"

# 2. 训练 Stage 1（23 层全幅 S4 宽幅双尺度 + 冻结 BN STE-QAT）
& $python -B tools/people_twostage/train_stage1.py --data-dir "$run/data" --out-dir "$run/stage1" --epochs 60 --steps 360 --qat-epochs 8

# 3. 挖掘 48x48 ROI（含机内一致暗光增益）并训练 Stage 2（18 层解耦双头 + 冻结 BN STE-QAT）
& $python -B tools/people_twostage/train_stage2.py --data-dir "$run/data" --stage1 "$run/stage1/stage1_best.pt" --out-dir "$run/stage2" --epochs 48 --steps 340 --qat-epochs 8

# 4. 导出定点权重头文件到插件目录
& $python -B tools/people_twostage/export.py --stage1 "$run/stage1/stage1_best.pt" --stage2 "$run/stage2/stage2_best.pt" --out-dir extensions/plugins/people_af
```

导出后可使用 LLVM 20 编译主、副功能镜像。以下命令不生成卡载入口文件，实机更新请使用配套的四文件卡载包。

```powershell
& $python -B extensions/build_modules.py --output artifacts/Z72MAIN.BIN --slave-output artifacts/Z72SMAIN.BIN
```
