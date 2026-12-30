# 在 Aster 中启用 Roman / Using Roman with Aster

Roman 单后端构建使用纯 C11 完成矢量绘制、Canvas 合成、图案采样、字形与阴影遮罩和模糊，无需准备、编译或链接 Cairo 或 Pixman。Aster 负责场景树、排版、图像解码、调度与平台适配。

*Roman's standalone Aster backend uses pure C11 for vector rendering, Canvas compositing, pattern sampling, glyph/shadow masks, and blurs — requiring zero Cairo or Pixman compilation or linkage. Aster handles scene graphs, typography, image decoding, scheduling, and platform integration.*

[主文档 / Main README](../../README.md) · [62 项同机性能对照 / Desktop Benchmarks](../../bench/README.md) · [25 个 CSS 效果差分 / CSS Diff Results](../../bench/results/css.csv)

---

## 构建与单测 / Build & Unit Tests

Roman 为纯 C11 实现，无需 CX 编译器，直接通过 `Roman.cmake` 由目标 C 工具链编译。在 `libs/roman` 根目录或上层目录运行：  
*Roman is pure C11 (no CX compiler required) and integrates directly through `Roman.cmake`:*

```sh
ASTER="$(cd ../aster/Aster && pwd)"
ROMAN="$(cd /path/to/roman && pwd)"
OUT="$ROMAN/build/host-roman"
cmake -S "$ASTER" -B "$OUT" -DCMAKE_BUILD_TYPE=Release \
  -DASTER_PROFILE=MCU_MINIMAL -DASTER_BACKEND_ROMAN=ON \
  -DASTER_ROMAN_ROOT="$ROMAN" -DASTER_BACKEND_CAIRO=OFF \
  -DASTER_BACKEND_THORVG=OFF -DASTER_BACKEND_GPU=OFF
cmake --build "$OUT" --target aster_view_demo aster_graphics_roman_test aster_graphics_test \
  aster_graphics_generated_test aster_graphics_raster_test aster_graphics_region_test \
  aster_graphics_clip_test aster_graphics_gradient_test aster_graphics_composite_test \
  aster_canvas_dash_test aster_canvas_pattern_test aster_canvas_paint_test \
  aster_blur_test aster_shadow_mask_test aster_shadow_test -j 8
ctest --test-dir "$OUT" -R '^aster_((graphics|canvas|shadow)_.*roman|blur|blur_gaussian_reference|shadow_mask|shadow_geometry_reference)$' --output-on-failure
python3 "$ROMAN/tests/aster/standalone.py" "$OUT"
"$OUT/runtime/aster_view_demo" --backend roman --app "$ASTER/examples/form-controls" \
  --viewport 320x240 --headless --budget-mib 8 --frames 1 --dump "$OUT/form.argb"
```

---

## 核心行为与能力 / Core Capabilities

- **几何与路径 / Geometry & Paths**：保留矩形、独立四角椭圆半径圆角框、奇偶边框与快速折线路径；通用路径支持 `move`/`line`/`quad`/`cubic`/`close`、非零/奇偶填充、31 层嵌套布尔裁剪树、完整描边展开（`MITER`/`BEVEL`/`ROUND` + `BUTT`/`ROUND`/`SQUARE` + 非等比 2×2 仿射变换）以及沿弧长延续相位的虚线（最多 8,192 条边、4,096 个色标）。
- **着色与滤波 / Paint & Filters**：支持实色、线性（含斜向 2-stop 513 项 LUT 单趟融合）、双圆径向与锥形（Conic）渐变（支持 `pad`/`repeat`/`reflect` 与可复用 `RomanGradientCache`）、双线性/面积降采样/双三次上采样图像、分轴重复/有限边界图案、A8 字形遮罩、Q16 小核卷积、大半径盒式模糊与 4×5 颜色矩阵。
- **隔离层与透视 / Layers & Perspective**：支持全部 15 种 CSS 混合模式与 `plus-lighter`；普通隔离组按 `128 × 64` 分块、遮罩组按两块 `128 × 32` 分块（每活跃层最多 32 KiB 像素内存）；透视节点使用无漂移逆单应矩阵按行采样；背景滤镜按块带邻域快照读取。核心无任何内部堆分配。

---

## Spica

指定 `-DSPICA_USE_ROMAN=ON` 后，macOS Spica 浏览器壳的顶栏、标签页与菜单全部改由 Roman 软件绘制（窗口合成仍由 Metal 负责），完全移除 `libcairo` 与 `libpixman` 静态库依赖。  
*Passing `-DSPICA_USE_ROMAN=ON` switches Spica's UI rendering to Roman (Metal still handles window compositing) and eliminates all `libcairo` and `libpixman` linkage.*

```sh
ROMAN="$(cd /path/to/roman && pwd)"
ASTER="$(cd ../aster/Aster && pwd)"
SPICA="$(cd ../aster/Spica && pwd)"
OUT="$ROMAN/build/desktop-roman"
APP="$ROMAN/build/spica-roman"
cmake -S "$ASTER" -B "$OUT" -DCMAKE_BUILD_TYPE=Release \
  -DASTER_PROFILE=DESKTOP_FULL -DASTER_HEADLESS_ONLY=ON -DASTER_BUILD_PLAYGROUNDS=OFF \
  -DASTER_BACKEND_ROMAN=ON -DASTER_ROMAN_ROOT="$ROMAN" -DASTER_BACKEND_CAIRO=OFF \
  -DASTER_BACKEND_THORVG=OFF -DASTER_BACKEND_GPU=OFF -DMCU_OPTIMIZE=OFF \
  -DSVG_ENABLE=ON -DWEBP_ENABLE=ON -DNET_ENABLE=ON -DHTTP_ENABLE=ON -DTLS_ENABLE=ON
cmake --build "$OUT" --target aster_view_demo aster_posix_net aster_posix_storage -j 8
cmake -S "$SPICA" -B "$APP" -DCMAKE_BUILD_TYPE=Release \
  -DASTER_ROOT="$ASTER" -DASTER_BUILD_DIR="$OUT" -DSPICA_USE_ROMAN=ON
cmake --build "$APP" -j 8
ctest --test-dir "$APP" -V
python3 "$ROMAN/tests/aster/standalone.py" "$OUT" --spica-build "$APP"
```

### 同配置体积与覆盖范围 / Binary Size & Coverage (macOS arm64, Apple M4)

- `spica_core_suite`（CPU 与 Metal 合成）、新建标签、挂起恢复、透明右键菜单与表面回收全部通过；[5 帧 960×640 差分](results/spica.csv)每帧平均绝对差 `0.01350–0.03734`；Aster 34 个示例在 [320×240](results/desktop.csv) 与 [960×640](results/desktop-wide.csv) 下两后端均 32/34 首帧无 JS 异常通过。

| [同配置 Spica 体积 / Spica Binary Size](results/spica-size.csv) | Cairo + Pixman | 旧 Roman + Pixman | **Roman 单后端 / Standalone** |
|---|---:|---:|---:|
| 可执行文件 / Executable | 8,314,488 B | 7,848,472 B | **7,467,736 B** |
| `strip -S -x` 后 / Stripped | 7,763,768 B | 7,375,528 B | **7,024,072 B (−9.5%)** |
| 整程序 `__text` / Total `__text` | 5,694,892 B | 5,353,048 B | **5,033,876 B** |
| 渲染库 `__text` / Renderer `__text` | 310,988 B | 23,480 B | **56,076 B** |
| 后端适配 `__text` / Backend Adapter `__text` | 64,996 B | 17,932 B | **23,504 B** |
| 像素适配 `__text` / Pixel Adapter `__text` | 9,280 B | 8,900 B | **2,324 B** |
| Pixman `__text` | 348,084 B | 346,344 B | **0 B** |

---

## MCU_MINIMAL 对照与回归 / MCU_MINIMAL Comparison & Regressions

在 macOS arm64 `MCU_MINIMAL` 单后端配置下对照 Cairo：  
*Single-backend `MCU_MINIMAL` comparison on macOS arm64:*

| 宿主开销 / Host Footprint | Cairo | **Roman** |
|---|---:|---:|
| `aster_view_demo` 文件 / Binary | 6,448,928 B | **5,602,032 B** |
| `strip -S -x` 后 / Stripped | 6,135,320 B | **5,395,464 B** |
| Mach-O `__TEXT` | 5,718,016 B | **5,013,504 B** |
| 播放器首屏引擎堆峰值 / Player First-Frame Heap Peak | 3,535,408 B | **3,505,688 B** |

- **34 示例与 8 场景差分**：[examples.csv](results/examples.csv) 两后端均 32/34 通过；[comparison.csv](results/comparison.csv) 中 240×280 播放器初始页四通道平均绝对差 `0.0195/255`。
- **25 项真实 HTML CSS 效果对照**：[../../bench/results/css.csv](../../bench/results/css.csv) 覆盖 15 种混合模式、`plus-lighter`、3D 透视与 8 组背景滤镜，全部通过像素差分上限校验。
- **Aster 图形 CTest**：纯 C11 `Roman.cmake` 下 23/23 图形/Canvas/阴影/模糊/SVG 测试全部通过（含 10/10 `*_roman` 用例）。

```sh
python3 "$ROMAN/tests/aster/compare.py" --roman "$OUT/runtime/aster_view_demo" \
  --cairo "$CAIRO_HOST" --aster "$ASTER" --font "$FONT" \
  --player "$ASTER/../sampleApps/apps/music-player/dist/react-slot-dew" --out "$OUT/compare"
python3 "$ROMAN/tests/aster/examples.py" --roman "$OUT/runtime/aster_view_demo" \
  --cairo "$CAIRO_HOST" --aster "$ASTER" --out "$OUT/compare"
```
