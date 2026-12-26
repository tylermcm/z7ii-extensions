# AF 模型训练 / AF model training

从公开数据集训练鸟类、飞机、车辆和人物 AF 候选模型。以下命令在仓库根目录运行。自行下载所选任务的数据集，按表中结构解包，并把 `path/to/datasets` 换成你的数据根目录。每次实验使用新的 `artifacts/` 输出目录。

Train AF candidate models using datasets you download yourself. Run the commands from the repository root, arrange the datasets for your chosen task as shown below, and replace `path/to/datasets` with your data directory. Use a fresh output directory under `artifacts/` for each experiment.

## 环境 / Environment

使用 Python 3.12 和适合你的设备的 PyTorch。全帧鸟类检测、缩放微调和人物眼点训练使用 CUDA。鸟类视频预处理需要 PATH 中的 `7z`。定点回放需要 LLVM Clang，车辆的 ARM 一致性检查还需要 Unicorn。

Use Python 3.12 and a PyTorch build for your device. Full-frame bird detection, scale fine-tuning, and human eye training require CUDA. Put `7z` on PATH for bird video preparation and LLVM Clang on PATH for fixed-point replay. Vehicle ARM parity also uses Unicorn. [PyTorch installation](https://pytorch.org/get-started/locally/)

```powershell
python -m pip install numpy opencv-python scipy unicorn
```

## 数据集 / Datasets

各路径以数据根目录为起点。使用前请查看数据集的使用条款。 Paths are relative to the data directory. Check each dataset's terms before use.

| 数据集 / Dataset                                                                                                                                  | 目录和标注 / Expected layout                                                                                                                                                                                                                                 |
| ------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| [CUB-200-2011](https://www.vision.caltech.edu/datasets/cub_200_2011/)                                                                              | `CUB_200_2011/` 下的 `images/`、`parts/part_locs.txt`、`images.txt`、`bounding_boxes.txt` 和 `train_test_split.txt`                                                                                                                              |
| [GBDD-1433-2023](https://github.com/yangyangtiaoguo/GBDD-1433-2023)                                                                                | `GBDD1433-2023/annotaions/*.json`、`GBDD1433-2023/images_mhx/images_mhx/`                                                                                                                                                                                |
| [FBD-SV-2024](https://www.nature.com/articles/s41597-025-04872-6)                                                                                  | `FBD-SV-2024/` 下的 `videos/train/`、`videos/val/` 和 `VID/labels.rar`                                                                                                                                                                               |
| [MBAOD](https://data.mendeley.com/datasets/zfc8hndczp/1)                                                                                           | `MBAOD/Annotations/COCO/<split>/_annotations.coco.json` 和 `MBAOD/Images/<split>/`。分区为 `Train - V1 - Clean`、`Valid`、`Test - Clean`。验证图片目录拼作 `Vaild`。 The validation image folder is spelled `Vaild`.                           |
| [FGVC-Aircraft 2013b](https://www.robots.ox.ac.uk/~vgg/data/fgvc-aircraft/)                                                                        | `fgvc-aircraft-2013b/data/` 下的 `images/`、`images_box.txt` 和 `images_{train,val,test}.txt`                                                                                                                                                        |
| [KI4Flight](https://doi.org/10.5281/zenodo.14258778)                                                                                               | `KI4Flight_public_dataset/boundingboxes.json` 及 JSON 中的相对图片路径。 Keep the relative image paths listed in the JSON.                                                                                                                                 |
| [CompCars](https://mmlab.ie.cuhk.edu.hk/datasets/comp_cars/)                                                                                       | `CompCars/data/` 下的 web-nature `image/`、`label/` 和 `train_test_split/classification/test.txt`                                                                                                                                                    |
| [Stanford Cars 镜像 / Mirror](https://www.kaggle.com/datasets/rickyyyyyyy/torchvision-stanford-cars)                                               | `StanfordCars/` 下的 `cars_train/`、`cars_test/`、`devkit/cars_train_annos.mat`、`devkit/cars_test_annos.mat`。如只有 `cars_test_annos_withlabels.mat`，复制到最后一个位置。 Copy `cars_test_annos_withlabels.mat` to the last path if needed. |
| [CrowdHuman](https://www.crowdhuman.org/)                                                                                                          | `CrowdHuman/` 下的 `annotation_{train,val}.odgt`、`CrowdHuman_train*.zip`、`CrowdHuman_val*.zip`。保留 ZIP。 Leave the images in their ZIP archives.                                                                                                 |
| [WIDER FACE](http://shuoyang1213.me/WIDERFACE/) 与 [RetinaFace 标注 / Labels](https://www.dropbox.com/s/7j70r3eepe4r2g/retinaface_gt_v1.1.zip?dl=0) | `WIDER_train/images/`、`WIDER_val/images/`、`retinaface_gt_v1.1/train/label.txt`。人脸验证读 `retinaface_gt_v1.1/val/label.txt` 或 `wider_face_split/wider_face_val_bbx_gt.txt`。                                                                  |

## 鸟类 / Birds

使用 CUB、GBDD、FBD 和 MBAOD。从头训练 S4 鸟身、鸟头和小鸟检测，再使用 `scale.py` 把带标注的鸟裁块缩放到五个尺寸区间并合成到 MBAOD 训练背景。标注随裁剪、缩放和偏移一起更新。合成帧监督小鸟分支，原图继续监督联合模型。先用校准分区确定门限，再回放留出数据。

Train the S4 detector with CUB, GBDD, FBD, and MBAOD. The scale augmenter composites labeled bird crops in five size bands onto MBAOD training backgrounds, transforming the labels with the crops. Synthetic frames supervise the small-bird branch. Calibration selects thresholds before held-out replay.

```powershell
$data = 'path/to/datasets'
$run = 'artifacts/bird-training'
$t = 'tools/bird_cascade'
python -B "$t/joint_data.py" $data "$run/cache"
python -B "$t/joint_data.py" $data "$run/cache" --video
python -B "$t/train_fine.py" "$run/cache" "$run/base"
python -B "$t/train_scale.py" float "$run/cache" "$run/scale" "$run/base/joint.pt"
python -B "$t/train_scale.py" qat "$run/cache" "$run/scale" "$run/base/joint.pt"
python -B "$t/validate_joint.py" "$run/cache" "$run/scale"
```

鸟眼使用 CUB 眼点和上面校准后的检测器。若只做鸟眼，可在以下两个命令中省略 `--joint`，使用仓库自带的旧级联检测器。 Bird eye training uses CUB landmarks. To train only the eye model, omit `--joint` from both commands to use the repository's legacy cascade.

```powershell
python -B "$t/train_eye.py" prepare "$data/CUB_200_2011" "$run/eye" --joint "$run/scale"
python -B "$t/train_eye.py" fit "$run/eye" --qat-epochs 3
python -B "$t/validate_eye.py" "$data/CUB_200_2011" "$run/eye" --joint "$run/scale" --header "$run/eye/calibrated_eye.h"
```

## 飞机与车辆 / Aircraft and vehicles

飞机使用 FGVC-Aircraft、KI4Flight 和 MBAOD。车辆使用 CompCars、Stanford Cars 和 MBAOD。训练说明列出数据准备、增强、权重导出及 Q9 定点回放命令。 Both workflows include data preparation, augmentation, weight export, and Q9 replay. [飞机训练 / Aircraft](../tools/aircraft_af/README.md) · [车辆训练 / Vehicles](../tools/vehicle_detector/README.md)

## 宠物（猫狗）/ Pets (cats and dogs)

猫狗检测沿用鸟类粗检网络 `Detector(False)`，支持整身框（`--target body`）与头部框（`--target head`）独立训练。公开数据源覆盖 Oxford-IIIT Pet、Stanford Dogs、Tsinghua Dogs（GitHub）以及用于正样本和负背景校准的 COCO 2017。 [宠物训练 / Pets](../tools/pet_af/README.md)

## 人物 / People

使用 CrowdHuman 训练独立人头模型，使用 WIDER FACE 训练独立人脸和眼点模型，眼点需要 RetinaFace 关键点。脚本内包含裁切、翻转和曝光增强。这里的输出用于独立模型的离线比较。发布版使用另行训练并经低照度校准的联合头脸 FPN。

Train standalone heads with CrowdHuman and standalone faces and eyes with WIDER FACE. Eye training needs RetinaFace landmarks. The scripts include crop, mirror, and exposure augmentation. These outputs are for standalone offline comparisons. The release uses a separately trained joint head-and-face FPN with low-light calibration.

```powershell
$data = 'path/to/datasets'
$run = 'artifacts/people-training'
python -B tools/head_af_train.py "$data/CrowdHuman" "$run/head"
python -B tools/face_af_wider.py $data "$run/face"
python -B tools/portrait_af/train_eyes.py $data "$run/eyes"
```
