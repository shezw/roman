# Roman vs Cairo + Pixman 桌面与扩展基准 / Desktop & Extended Benchmarks

[嵌入式实板对照 / Embedded Board Benchmarks](boards.md)记录 RK3506J（纯 CPU 0 NEON、默认构建与满配 NEON 三组，全部 **62/62**）和 ESP32-S3（Dew V84，对照 Cairo + Pixman 与 ThorVG 1.1.2）的实测数据。本文记录 Apple M4 桌面端 62 项全量实测、13 项高频 2D 扩展场景及多核 2D 扩展数据。

*[Embedded Board Benchmarks](boards.md) covers RK3506J (Pure CPU, Default, and Full NEON — all **62/62**) and ESP32-S3 (Dew V84, vs Cairo + Pixman and ThorVG 1.1.2). This document covers Apple M4 62-op desktop results, 13 extended 2D workloads, and multi-core 2D scaling.*

---

## 桌面端 62 项全量实测（2026-12-30，纯 C11 核心）/ Desktop 62-Op Suite (Pure C11)

在 Apple M4（macOS arm64，Apple Clang 21，Release）上用[同一驱动](aster.c)交替运行 Cairo + Pixman、Roman 纯 C11 标量与 Roman 默认 NEON（11 轮 × 64 次，纯构建项 6,400 次，单位 µs/次，取 11 轮中位数；`192 × 112` 预乘 ARGB32 画布）：

*Measured on Apple M4 (macOS arm64, Apple Clang 21, Release) using [aster.c](aster.c) alternating Cairo + Pixman, Roman pure-C11 scalar, and Roman default NEON (11 rounds × 64 cycles, 6,400 for build-only, median µs/op on a `192 × 112` premultiplied ARGB32 canvas):*

- **62/62 全部领先 / 62/62 Wins**：几何均值 **4.80×**，62 项总耗时 **2,571.9 µs** vs Cairo **13,180.7 µs**（总加速比 **5.12×**）；纯标量总耗时 **3,354.5 µs**（相对 Cairo 仍达 **3.93×**）。
- **逐字节一致 / Bit-Exact Parity**：62 项 NEON 与标量输出逐字节一致（含无漂移 3D 透视投影）。完整数据见 [desktop-summary.csv](results/desktop-summary.csv) 与 [desktop-samples.csv](results/desktop-samples.csv)（早期基线归档在 [summary.csv](results/summary.csv) 与 [border-summary.csv](results/border-summary.csv)）。

### 界面与组合绘制（19 项）/ UI & Composited Scene Ops (19 Ops)

| 操作 / Operation | Cairo + Pixman (µs) | Roman 标量 / Scalar (µs) | Roman NEON (µs) | 加速比 / Speedup |
|---|---:|---:|---:|---:|
| 直角填充 `rect` | 21.03 | 4.97 | **2.50** | **8.41×** |
| 实色圆角 `round` | 37.66 | 6.38 | **4.17** | **9.03×** |
| 仅重建圆角节点 `round_build_only` | 0.26 | 0.14 | **0.13** | **1.99×** |
| 重建并画实色圆角 `round_rebuild` | 37.66 | 6.78 | **4.45** | **8.46×** |
| 圆角加边框 `round_border` | 48.36 | 9.33 | **7.64** | **6.33×** |
| 圆角裁剪图片 `round_photo` | 46.94 | 17.42 | **9.50** | **4.94×** |
| 圆角图片加边框 `round_photo_border` | 58.41 | 21.17 | **12.39** | **4.71×** |
| 阴影实色卡片，复用 `shadow_card` | 74.75 | 24.20 | **12.92** | **5.79×** |
| 阴影实色卡片，重建 `shadow_card_rebuild` | 1,028.34 | 130.91 | **123.64** | **8.32×** |
| 阴影图片卡片，复用 `shadow_photo` | 84.94 | 35.34 | **19.05** | **4.46×** |
| 阴影图片卡片，重建 `shadow_photo_rebuild` | 1,047.84 | 147.56 | **129.25** | **8.11×** |
| 水平渐变圆角 `round_gradient_x` | 21.44 | 17.70 | **8.88** | **2.42×** |
| 斜向渐变圆角 `gradient` | 21.95 | 24.67 | **13.33** | **1.65×** |
| 透明组 `group` | 59.81 | 30.22 | **10.81** | **5.53×** |
| 透视组 `perspective` | 133.44 | 106.22 | **78.48** | **1.70×** |
| 背景模糊与亮度 `backdrop` | 1,654.95 | 208.48 | **182.44** | **9.07×** |

### 像素合成、字形、滤波与混合模式（43 项）/ Pixel, Glyph, Filter & Blend Ops (43 Ops)

| 操作 / Operation | Cairo + Pixman (µs) | Roman 标量 / Scalar (µs) | Roman NEON (µs) | 加速比 / Speedup |
|---|---:|---:|---:|---:|
| 整幅 `over` | 32.64 | 18.20 | **6.80** | **4.80×** |
| 整幅 `add` | 19.94 | 6.09 | **2.30** | **8.68×** |
| 整幅 `copy` | 1.94 | 1.27 | **1.39** | **1.39×** |
| `in` / `out` / `dst_in` / `dst_out` | 5.86–6.28 | 5.33–5.80 | **4.16–4.31** | **1.36–1.51×** |
| `atop` / `dst_atop` / `xor` | 43.92–44.83 | 7.88–8.28 | **6.06–6.27** | **7.01–7.36×** |
| 遮罩拷贝 `masked_copy` | 45.50 | 26.11 | **5.50** | **8.27×** |
| 分数裁剪 `clip_in` | 52.91 | 7.58 | **7.30** | **7.25×** |
| 字形写入 ARGB / A8 (`glyph` / `glyph_a8`) | 41.92–52.17 | 11.84–31.38 | **1.64–6.02** | **6.97–31.80×** |
| 阴影双线性着色 `shadow_bilinear` | 90.25 | 47.77 | **10.23** | **8.82×** |
| 四点双线性插值 `bilinear` | 68.44 | 78.42 | **39.89** | **1.72×** |
| 重复图案 / 有限图案 (`repeat` / `finite`) | 214.45 / 1,265.19 | 122.31 / 126.20 | **126.17 / 123.58** | **1.70× / 10.24×** |
| ARGB 高斯 / 盒式模糊 (`gaussian_argb` / `box_argb`) | 2,016.23 / 247.12 | 195.94 / 162.14 | **205.56 / 97.78** | **9.81× / 2.53×** |
| 正片叠底/滤色/叠加/强光/差值/排除 (6 Blend Ops) | 52.64–79.09 | 24.70–82.52 | **6.89–13.62** | **4.93–11.00×** |
| 颜色减淡 / 加深 / 柔光 (Dodge / Burn / Soft Light) | 142.62–209.52 | 75.17–117.22 | **78.42–119.98** | **1.51–2.24×** |
| 色相 / 饱和度 / 颜色 / 明度 (HSL Blend Modes) | 142.19–304.66 | 100.84–208.25 | **103.84–208.89** | **1.07–1.46×** |

---

## 扩展常用 2D 场景实测（13 项）/ Extended 2D Benchmarks (13 Ops)

同画布 `192 × 112` 下对比 Cairo + Pixman（RK3506J 开启 Pixman ARM NEON 汇编），**Apple M4 13/13**、**RK3506J NEON 13/13** 全部领先：  
*Same `192 × 112` canvas vs Cairo + Pixman (Pixman ARM NEON enabled on RK3506J): **13/13 wins on Apple M4** and **13/13 wins on RK3506J NEON**:*

| 场景 / Workload | M4 Roman (µs) | M4 Cairo (µs) | M4 比值 | RK3506 Roman (µs) | RK3506 FastCairo (µs) | RK 比值 | MAE |
|---|---:|---:|---:|---:|---:|---:|---:|
| `radial_2stop`（双色径向 / 2-stop radial） | **33.73** | 170.02 | **5.04×** | **896.3** | 5,260.8 | **5.87×** | 0.023 |
| `radial_4stop`（四色径向 / 4-stop radial） | **36.64** | 147.41 | **4.02×** | **897.7** | 5,350.9 | **5.96×** | 0.060 |
| `radial_focal`（偏心焦点径向 / focal radial） | **55.64** | 179.11 | **3.22×** | **1,204.4** | 5,659.5 | **4.70×** | 0.052 |
| `linear_4stop`（四色斜向线性 / 4-stop linear） | **16.83** | 36.67 | **2.18×** | **585.3** | 1,018.9 | **1.74×** | 0.056 |
| `linear_repeat`（重复线性渐变 / repeat linear） | **26.31** | 130.42 | **4.96×** | **520.8** | 3,323.5 | **6.38×** | 0.027 |
| `image_scale`（0.75× 双线性缩放 / scale） | **20.48** | 90.42 | **4.42×** | **513.3** | 626.9 | **1.22×** | 0.059 |
| `image_rotate`（15° 旋转贴图 / rotate） | **184.91** | 298.91 | **1.62×** | **3,254.7** | 6,893.8 | **2.12×** | 0.022 |
| `path_star`（五角星填充 / star fill） | **14.88** | 53.77 | **3.61×** | **374.9** | 580.3 | **1.55×** | 0.041 |
| `path_blob`（曲线闭环填充 / cubic fill） | **29.77** | 99.70 | **3.35×** | **577.0** | 945.1 | **1.64×** | 0.141 |
| `path_stroke`（曲线圆头描边 / round stroke） | **13.92** | 15.12 | **1.09×** | **399.4** | 431.0 | **1.08×** | 0.089 |
| `path_dash`（曲线虚线描边 / dashed stroke） | **11.28** | 36.97 | **3.28×** | **379.5** | 1,023.2 | **2.70×** | 0.099 |
| `backdrop_matrix`（背景颜色矩阵 / color matrix） | **171.67** | 279.03 | **1.63×** | **5,998.6** | 8,200.5 | **1.37×** | 0.002 |
| `path_radial`（曲线径向填充 / path radial） | **44.30** | 187.58 | **4.23×** | **1,233.2** | 5,374.4 | **4.36×** | 0.059 |

---

## 多核 2D 条带扩展实测 / Multi-Core 2D Strip Scaling

通过无锁条带切分 `roman_slice_band` / `roman_slice_clip` 在 Apple M4（1T/2T/4T/8T，µs）与 RK3506J（1T/2T/3T，ms）实测：  
*Lock-free strip partitioning via `roman_slice_band` / `roman_slice_clip` on Apple M4 (µs) and RK3506J (ms):*

| 2D 负载 / Workload | M4 1T (µs) | M4 最佳 / Best (µs) | M4 加速比 | RK3506 1T (ms) | RK3506 3T (ms) | RK 3T 加速比 |
|---|---:|---:|---:|---:|---:|---:|
| `Clear 1280×720` | 77.2 | **47.3** (4T) | **1.63×** | — | — | 1.04× (BW bound) |
| `AlphaBox 1280×720` | 145.0 | **71.2** (2T) | **2.04×** | — | — | — |
| `Blit 1:1 OVER 800×480` | 155.8 | **74.1** (4T) | **2.10×** | 8.42 | **3.32** | **2.54×** |
| `Scale Up 160×90 → 1280×720` | 339.8 | **169.6** (4T) | **2.00×** | 11.06 | **3.82** | **2.90×** |
| `Radial Grad 468×430` (`d²`) | 120.4 | **72.9** (2T) | **1.65×** | 5.44 | **1.97** | **2.77×** |
| `Vector Fill Star 400×400` | 134.4 | **78.3** (2T) | **1.72×** | 4.65 | **1.93** | **2.41×** |
| `Vector Stroke Circle 346×347` | 60.5 | **34.5** (2T) | **1.75×** | 2.04 | **0.81** | **2.53×** |

---

## 像素精度、内存与复测 / Accuracy, Memory & Reproduction

- **像素精度 / Accuracy**：62 项 NEON 与标量输出逐字节一致。[bench.py](bench.py) 校验与 Cairo 的单通道最大差与平均绝对差上限（像素及混合模式 `1 / 0.5`，分数裁剪 `8 / 0.1`，圆角及卡片 `24 / 0.25`，透视/滤镜/渐变/透明组 `16 / 0.25`）。
- **堆增量 / Heap Delta**：预热后 Aster 分配器最高存活字节增量：实色圆角复用 **0 B**（Cairo 19,160 B），透明组 **32,808 B**（Cairo 74,776 B），透视 **86,280 B**（Cairo 168,808 B），背景模糊加亮度 **139,848 B**（Cairo 234,192 B）。

```sh
# 分别构建 Cairo 与 Roman 两个 Aster DESKTOP_FULL Unix Makefiles 目录后运行 / After building Cairo & Roman Aster dirs:
for build in "$CAIRO_BUILD" "$ROMAN_BUILD"; do
  cmake --build "$build" --target aster_graphics_test aster_view_demo -j 8
done
python3 bench/bench.py --aster "$ASTER_ROOT" \
  --cairo "$CAIRO_BUILD" --roman "$ROMAN_BUILD" --out /tmp/roman-bench \
  --rounds 11 --cycles 64
python3 tests/aster/effects.py \
  --cairo "$CAIRO_BUILD/runtime/aster_view_demo" \
  --roman "$ROMAN_BUILD/runtime/aster_view_demo" --out /tmp/roman-bench/css.csv
```
