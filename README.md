<!--
    Roman · Pure C11 2D Graphics Pipeline
    libs/roman/README.md    2026-12-30
     ______     __  __     ______     ______     __     __
    /\  ___\   /\ \_\ \   /\  ___\   /\___  \   /\ \  _ \ \
    \ \___  \  \ \  __ \  \ \  __\   \/_/  /__  \ \ \/ ".\ \
     \/\_____\  \ \_\ \_\  \ \_____\   /\_____\  \ \__/".~\_\
      \/_____/   \/_/\/_/   \/_____/   \/_____/   \/_/   \/_/.com

    @link    : https://shezw.com
    @author  : shezw
    @email   : hello@shezw.com
-->

# Roman

**纯 C11、无堆分配、零外部依赖的通用 2D 图形管线。** 调用方提供画布与工作区，Roman 完成从矢量路径、渐变、图像、字形遮罩、滤镜到最终像素合成的全链路绘制。已作为单后端驱动 [Aster 图形引擎](tests/aster/README.md) 与 macOS [Spica 浏览器壳](tests/aster/README.md#spica)，运行时无需 Cairo 或 Pixman。

**A pure C11, zero-heap, zero-dependency 2D graphics pipeline.** The caller owns the framebuffer and scratch workspaces; Roman renders vector paths, gradients, images, glyph masks, filters, and compositing directly into caller memory. Already ships as a standalone backend for [Aster](tests/aster/README.md) and the macOS [Spica](tests/aster/README.md#spica) shell without Cairo or Pixman.

[桌面与扩展基准 / Desktop & Extended Benchmarks](bench/README.md) · [嵌入式实板对照 / Embedded Board Benchmarks](bench/boards.md) · [Aster 与 Spica 集成 / Aster & Spica Integration](tests/aster/README.md)

```c
#include <assert.h>
#include "roman.h"

int main(void) {
    uint32_t pixels[224 * 80] = {0};
    RomanTarget target = {pixels, 220, 80, 224};
    RomanWindow clip = {0, 0, 220, 80};

    roman_clear_rect(target, 0, 0, 220, 80, 0xff121417u);
    RomanShape card = {.bounds = {8, 8, 198, 71}, .rx = {8, 8, 8, 8}, .ry = {8, 8, 8, 8}};
    roman_fill_box(target, clip, &card, NULL, 0xff1e232au);
    RomanShape bar = {.bounds = {16, 59, 190, 63}, .rx = {2, 2, 2, 2}, .ry = {2, 2, 2, 2}};
    roman_fill_box(target, clip, &bar, NULL, 0xff3a86ffu);
    assert(pixels[60 * 224 + 40] == 0xff3a86ffu);
    return 0;
}
```

---

## 基准与项目实测总览 / Benchmark Summary

### 跨平台总览 / Cross-Platform Overview

| 平台与对照 / Platform & Baseline | 基础基准 / Base Micro-Bench | 项目实战 / Real-World Project Bench | 体积与内存 / Footprint & RAM |
|---|---|---|---|
| **Apple M4** (macOS arm64, NEON) vs Cairo + Pixman | **62/62 全胜**，几何均值 **4.80×**，总耗时 **2.57 vs 13.18 ms (5.12×)**；扩展 **13/13**；多核 2T–4T **1.63×–2.10×** | **Spica 浏览器壳**（同配置 macOS）：0 依赖 Cairo/Pixman，渲染层 `__text` 缩减 **91.5%** | Spica `strip` **7.02 vs 7.76 MB (−740 KB)**；渲染库 `__text` **56 KB vs 659 KB** |
| **RK3506J** (Cortex-A7 1.2 GHz, 纯 CPU 0 NEON) vs Cairo | **62/62 全胜**，几何均值 **2.29×**，总耗时 **131.4 vs 462.8 ms (3.52×)** | —（实板默认启用 ARMv7 NEON） | `strip` 体积 **358 KB vs 1,227 KB** |
| **RK3506J** (1× / 3× Cortex-A7, NEON) vs Pixman NEON | 单核 **62/62**（几何均值 **2.72×**，总 **4.02×**）+ 扩展 **13/13**；3 核 2D 原语 **1.79×–2.90×** | **6/6 Aster 动态应用全胜**（3 核：`kiosk-react` **31.2 vs 24.5 FPS**，`kiosk-vue` **30.6 vs 25.5 FPS**，`raf-ui-cards` **15.5 vs 11.2 FPS**） | `strip` 体积 **363 KB vs 1,428 KB**；单图混合额外堆 **0 B vs 86 KB** |
| **ESP32-S3** (Dew V84, 240 MHz) vs Cairo + Pixman (`-O3`) | **60/62 胜**（`copy` 0.08% 内持平），几何均值 **2.12×**，总耗时 **1,079.0 vs 3,179.0 ms (2.95×)**；斜向渐变 **3.77×** | —（Dew 项目直接对照更快的 ThorVG，见下） | 固件 **427 KB vs 1,052 KB**；主栈 **22.7 KB vs 36.1 KB** |
| **ESP32-S3** (Dew V84, 240 MHz) vs **ThorVG 1.1.2** | 44 项有效可比 **39/44 胜**，几何均值 **1.66×**，总耗时 **696.8 vs 1,916.7 ms (2.75×)**；斜向渐变 **1.01×** | **Dew 1.69" 音乐播放器 (240×280) 7/7 场景全胜**：绘制快 **1.14×–1.38×**，冷启首帧 **98.2 vs 117.5 ms (1.20×)** | 播放器固件 **4.65 vs 4.98 MiB (−346 KiB)**；Aster 峰值内存 **−107 KiB** |
| **Cortex-M4** (`-Oz`, freestanding, 静态分析) | — | — | `ROMAN_LITE` `.text` **7,832 B**（零 `f64`/`libm`）；全量单文件 `.text` **65,934 B**，普通填充主栈 **6,008 B** |

---

### 1. 基础原语基准 / Base Graphics Benchmarks

同画布 `192 × 112` 预乘 ARGB32，驱动源码 [bench/aster.c](bench/aster.c)（纯渲染与提交耗时，不含布局/送屏；所有项通过像素误差与 CRC/SHA-256 校验）。详细 62 项与 13 项全表见 [bench/README.md](bench/README.md) 与 [bench/boards.md](bench/boards.md)。

*Same `192 × 112` premultiplied ARGB32 target driven by [bench/aster.c](bench/aster.c) (pure render + submit time, excluding layout and display flush; all outputs verified against pixel tolerance and CRC/SHA-256). See [bench/README.md](bench/README.md) and [bench/boards.md](bench/boards.md) for complete tables.*

#### 1.1 62 项主套件代表操作 / Representative Ops from the 62-Op Suite

| 操作 / Operation | M4 Cairo / **Roman** (µs) | M4 比值 | RK3506 NEON Cairo / **Roman** (ms) | RK 比值 | ESP32-S3 Cairo / ThorVG / **Roman** (ms) | ESP 比值 (vs Cairo / TVG) |
|---|---:|---:|---:|---:|---:|---:|
| 直角填充 `rect` | 21.03 / **2.50** | **8.41×** | 0.204 / **0.142** | **1.44×** | 5.25 / 6.49 / **4.49** | **1.17× / 1.44×** |
| 实色圆角 `round` | 37.66 / **4.17** | **9.03×** | 0.569 / **0.258** | **2.21×** | 10.24 / 6.48 / **4.82** | **2.12× / 1.34×** |
| 圆角加边框 `round_border` | 48.36 / **7.64** | **6.33×** | 1.060 / **0.375** | **2.83×** | 17.19 / 6.57 / **5.45** | **3.15× / 1.21×** |
| 阴影实色卡片重建 `shadow_card_rebuild` | 1,028.34 / **123.64** | **8.32×** | 31.844 / **4.431** | **7.19×** | 198.63 / 189.20 / **42.72** | **4.65× / 4.43×** |
| 水平渐变圆角 `round_gradient_x` | 21.44 / **8.88** | **2.42×** | 1.021 / **0.363** | **2.81×** | 30.84 / 8.27 / **6.77** | **4.56× / 1.22×** |
| 斜向渐变圆角 `gradient` (2-stop) | 21.95 / **13.33** | **1.65×** | 1.019 / **0.851** | **1.20×** | 30.91 / 8.27 / **8.20** | **3.77× / 1.01×** |
| 透明组 `group` | 59.81 / **10.81** | **5.53×** | 1.160 / **0.789** | **1.47×** | 22.74 / 11.35 / **10.23** | **2.22× / 1.11×** |
| 背景模糊+亮度 `backdrop` | 1,654.95 / **182.44** | **9.07×** | 57.937 / **15.139** | **3.83×** | 474.42 / — / **84.11** | **5.64× / —** |
| 整幅合成 `over` | 32.64 / **6.80** | **4.80×** | 0.305 / **0.279** | **1.09×** | 6.92 / 6.95 / **6.38** | **1.08× / 1.09×** |
| 字形 A8 `glyph_a8` | 52.17 / **1.64** | **31.80×** | 0.101 / **0.079** | **1.27×** | 8.24 / 8.31 / **2.16** | **3.81× / 3.85×** |
| 阴影双线性着色 `shadow_bilinear` | 90.25 / **10.23** | **8.82×** | 2.689 / **1.234** | **2.18×** | 17.19 / 17.60 / **8.91** | **1.93× / 1.97×** |
| ARGB 高斯模糊 `gaussian_argb` | 2,016.23 / **205.56** | **9.81×** | 67.218 / **11.105** | **6.05×** | 348.20 / 348.23 / **74.82** | **4.65× / 4.65×** |
| 正片叠底 `blend_multiply` | 79.09 / **7.19** | **11.00×** | 1.94 / **0.50** | **3.88×** | 22.8 / — / **10.36** | **2.20× / —** |
| **套件总耗时 / Suite Total** | **13,180.7 / 2,571.9 µs** | **5.12× (62/62)** | **431.96 / 107.53 ms** | **4.02× (62/62)** | **3,179.0 / 1,916.7\* / 1,079.0 ms** | **2.95× / 2.75×\*** |

> \* ESP32-S3 ThorVG 对照仅计 44 项 ThorVG 实际支持且有效绘制的用例（10 项混合模式返回 `UNSUPPORTED`，`backdrop`/`perspective` 等 8 项忽略渲染；Roman 在 44 项中总耗时 **696.84 ms** vs ThorVG **1,916.66 ms**，胜 **39/44**）。  
> \* *ESP32-S3 ThorVG totals cover the 44 valid comparable ops (10 blend modes return `UNSUPPORTED` and 8 ops such as `backdrop`/`perspective` are ignored by ThorVG; Roman totals **696.84 ms** vs ThorVG **1,916.66 ms**, winning **39/44**).*

#### 1.2 扩展常用 2D 原语与多核条带扩展 / Extended 2D Ops & Multi-Core Scaling

- **13 项高频 2D 扩展场景**（径向/焦点渐变、多色标/重复线性、缩放/旋转贴图、星形/曲线填充、虚线描边、背景颜色矩阵）：Apple M4 **13/13**（**1.09×–5.04×**，径向渐变 **3.22×–5.04×**，缩放贴图 **4.42×**）、RK3506J NEON **13/13**（**1.08×–6.38×**，径向渐变 **4.70×–5.96×**）。完整明细见 [bench/README.md](bench/README.md#扩展常用-2d-场景实测13-项--extended-2d-benchmarks-13-ops)。
- **无锁条带多核扩展（`roman_slice_band` / `roman_slice_clip`）**：RK3506J 3 核下 720p 双线性缩放 **2.90×**、468×430 径向渐变 **2.77×**、矢量路径填充/描边 **2.41×–2.53×**；Apple M4 2T–4T 下 720p 清屏 **47.3 µs (1.63×)**、半透明框 **71.2 µs (2.04×)**、800×480 Blit **74.1 µs (2.10×)**、720p 缩放 **169.6 µs (2.00×)**。

---

### 2. 项目实战基准 / Real-World Project Benchmarks

#### 2.1 RK3506J（3× Cortex-A7 1.2 GHz）：Aster 6 款动态 UI 应用（`QJS + Roman` vs `QJS + Cairo`）

同一套 Aster 运行时与 QuickJS，仅切换图形后端；`rend` 为纯渲染耗时，`FPS` 为含 JS、样式、布局、渲染和提交的实机端到端帧率。  
*Same Aster runtime and QuickJS on RK3506J, swapping only the graphics backend; `rend` is pure rendering time and `FPS` is full end-to-end frame rate.*

| 应用场景 / App (Resolution) | Roman 1T (`rend` / FPS) | **Roman 3T (`rend` / FPS)** | Cairo 1T (`rend` / FPS) | Cairo 3T (`rend` / FPS) | 3T 领先 / Gain |
|---|---|---|---|---|---|
| **`kiosk-react`** (1024×600) | 18.26 ms / 25.5 | **13.24 ms / 31.2 FPS** | 20.92 ms / 24.6 | 21.21 ms / 24.5 FPS | **`rend` 1.60×, FPS +27.3%** |
| **`kiosk-vue`** (1280×720) | 15.45 ms / 27.4 | **13.49 ms / 30.6 FPS** | 19.60 ms / 25.0 | 19.51 ms / 25.5 FPS | **`rend` 1.45×, FPS +20.0%** |
| **`raf-ui-cards`** (800×480) | 25.14 ms / 15.5 | **25.04 ms / 15.5 FPS** | 48.96 ms / 11.2 | 49.50 ms / 11.2 FPS | **`rend` 1.98×, FPS +38.4%** |
| **`raf-canvas`** (800×480) | 4.55 ms / 32.6 | **3.45 ms / 43.8 FPS** | 7.29 ms / 34.9 | 4.80 ms / 38.4 FPS | **`rend` 1.39×, FPS +14.1%** |
| **`keyframes-lab`** (800×480) | 8.18 ms / 60.2 | **7.58 ms / 60.0 FPS** | 11.24 ms / 60.0 | 11.29 ms / 60.0 FPS | **`rend` 1.49× (60 FPS cap)** |
| **`ai-pet-vue`** (240×280) | 0.74 ms / ff 82.7 ms | **0.72 ms / ff 78.2 ms** | 1.07 ms / ff 94.9 ms | 1.07 ms / ff 95.3 ms | **`rend` 1.49×, ff −17.9%** |

#### 2.2 ESP32-S3（VaporKit Dew V84）：1.69" 真实音乐播放器（240×280，Aster + Roman vs ThorVG 1.1.2）

同机 3 轮自动化交互实测（`draw` = 纯绘制耗时中位数，`rAF` = 含 JS/布局/绘制/送屏回调间隔；全部 7/7 场景 Roman 胜出）：  
*Same-board 3-round automated interaction test (`draw` = median render time, `rAF` = full JS/layout/render/flush frame interval; Roman wins 7/7 scenes):*

| 真实 UI 场景 / Real UI Scene (240×280) | Roman `draw` | ThorVG `draw` | 绘制领先 / Draw Gain | Roman `rAF` | ThorVG `rAF` |
|---|---:|---:|---:|---:|---:|
| 冷启动首帧 / Cold first frame | **98.16 ms** | 117.53 ms | **1.20×** | — | — |
| 整屏背景切换 / Full-screen redraw (36 f) | **49.38 ms** | 56.42 ms | **1.14×** | **107.70 ms** | 114.70 ms |
| 播放页 → 曲库 / Switch to library (1st f) | **82.74 ms** | 104.66 ms | **1.26×** | **306.56 ms** | 329.38 ms |
| 曲库 → 播放页 / Switch to player (1st f) | **71.57 ms** | 87.69 ms | **1.23×** | **302.91 ms** | 319.74 ms |
| 封面水平平移 / Cover slide (36 f) | **19.37 ms** | 23.01 ms | **1.19×** | **83.78 ms** | 86.91 ms |
| 封面透明度渐变 / Cover opacity fade (36 f) | **19.19 ms** | 26.39 ms | **1.38×** | **82.56 ms** | 89.61 ms |
| 进度条缩放 / Progress bar `scaleX` (36 f) | **37.87 ms** | 47.48 ms | **1.25×** | **103.67 ms** | 113.10 ms |
| **固件与内存 / Firmware & Aster Peak RAM** | **4.65 MiB / 2.72 MiB** | 4.98 MiB / 2.82 MiB | **−346 KiB / −107 KiB** | — | — |

#### 2.3 macOS（Apple M4）：Spica 浏览器壳（Aster + Roman vs Cairo + Pixman）

同配置 `DESKTOP_FULL` + XJS + SVG 构建，详见 [tests/aster/README.md](tests/aster/README.md#spica)：  
*Identical `DESKTOP_FULL` + XJS + SVG configuration; see [tests/aster/README.md](tests/aster/README.md#spica):*

| 指标 / Metric | Cairo + Pixman | **Roman** | 变化 / Delta |
|---|---:|---:|---:|
| 剥离后可执行文件 / Stripped Binary (`strip -S -x`) | 7,763,768 B | **7,024,072 B** | **−739,696 B (−9.5%)** |
| 渲染库 `__text` / Renderer `__text` (Cairo + Pixman vs Roman) | 659,072 B (311K + 348K) | **56,076 B** | **−91.5%** |
| 后端 + 像素适配 `__text` / Backend + Pixel Adapter `__text` | 74,276 B | **25,828 B** | **−65.2%** |
| Pixman / Cairo 动态或静态依赖 / Cairo & Pixman Linkage | 有 / Linked | **0 B / None** | 完全去依赖 / Zero |

---

## 目录结构与构建接入 / Layout & Integration

### 目录结构 / Directory Layout

```text
libs/roman/
├── CMakeLists.txt           # 独立 CMake 构建 / Standalone CMake build
├── Roman.cmake              # 集成辅助模块 / CMake helper: roman_attach(target)
├── verify.sh                # 完整 C11 验证套件 / Full C11 verification suite
├── include/
│   └── roman.h              # 唯一公开 C11 头文件 / Public C11 API header
├── src/
│   ├── roman.c              # 公开 API 入口与 SIMD 派发 / Public API & SIMD dispatch
│   ├── roman_internal.h     # 内部声明与内联原语 / Internal headers & helpers
│   ├── platform/            # simd.h, neon.h (ARM64/ARMv7), sse2.h (x86/x64)
│   ├── composite/           # argb.c, blend.c, filter.c, format.c, matrix.c, modes.c
│   ├── geometry/            # line.c, path.c, stroke.c
│   ├── paint/               # image.c, ink.c, pattern.c, project.c
│   ├── raster/              # coverage.c, path.c
│   └── scene/               # canvas.c, scene.c, tiles.c
├── dist/                    # 单文件 C11 发行包 / Single-file amalgamations (Full & Lite)
├── examples/                # c_quickstart.c, aqueduct.c, card.c
├── tests/                   # roman_test.c, layers_test.c, platform.c, aster/
├── bench/                   # 62 项 Aster 基准与实板记录 / Benchmarks & board results
└── scripts/dist.sh          # 单文件打包脚本 / Amalgamation generator
```

### 构建方式 / Building & Embedding

Roman 完全基于标准 C11，支持模块化源码与单文件发行包两种方式，无需任何外部运行库或额外编译器。  
*Roman is pure standard C11, supporting both modular CMake builds and drop-in single-file amalgamations with zero external runtimes.*

- **单文件发行包 / Single-File Amalgamation (`dist/`)**：
  - `dist/roman.h` + `dist/roman_amalgamation.c`（481 KB）：完整 2D 引擎，自动启用 ARM NEON 或 x86/x86-64 SSE2/SSSE3。
  - `dist/roman.h` + `dist/roman_lite_amalgamation.c`（104 KB）：轻量 MCU 档位（`ROMAN_LITE`，Cortex-M4 `-Oz` 下 `.text` 仅 **7,832 B**，零双精度软浮点、零 `libm`）。
- **模块化源码 / Modular CMake (`CMakeLists.txt` & `Roman.cmake`)**：通过 `add_subdirectory` 链接 `roman`，或在外部工程中 `include(Roman.cmake)` 后调用 `roman_attach(target)`。

```sh
# 方式 1：单文件 C11 直接编译示例（零依赖） / Option 1: Direct single-file C11 compile
cc -std=c11 -O2 -Idist examples/c_quickstart.c dist/roman_amalgamation.c -lm -o quickstart
./quickstart

# 方式 2：独立 CMake 构建 / Option 2: Standalone CMake build
cmake -S . -B build/standalone -DROMAN_BUILD_EXAMPLES=ON
cmake --build build/standalone
```

CMake 选项 / CMake Options：`ROMAN_LITE=ON`（MCU 轻量档位 / lightweight MCU profile）、`ROMAN_ENABLE_SIMD=OFF`（强制纯标量 / force scalar）、`ROMAN_USE_AMALGAMATION=ON`（使用 `dist/` 单文件 / build from amalgamation）。

---

## 架构与能力 / Architecture & Capabilities

```mermaid
flowchart TD
    A["Aster / C11 Callers"] --> B["Public C11 API · include/roman.h & src/roman.c"]
    B --> S["Scene · Optional Retained Dirty-Tile Layer"]
    B --> C["Canvas · Borrowed Target & Clip"]
    S --> C
    S --> T["Tiles · Workspace Tile Iterator"]
    B --> T
    C --> G["Geometry · Boxes, Polylines, Paths, Strokes"]
    G --> R["Raster · 16x16 Box Coverage & Edge-Table Scan"]
    R --> P["Paint · Gradients, Images, Patterns, Homography"]
    P --> M["Composite · Porter-Duff, Blends, Masks, Filters"]
    B --> M
    M --> X["Scalar C11 Core"]
    M --> N["Platform SIMD · ARM NEON / x86 SSE2"]
    M --> H["Accel · Optional 2D Hardware Hooks (RomanAccelOps)"]
    X --> D["Caller Buffers · ARGB32 / RGB565 / RGBA8888 / A8"]
    N --> D
    H --> D
```

| 层 / Layer | 源码与能力 / Sources & Capabilities |
|---|---|
| 几何与光栅化 / Geometry & Raster | [src/geometry/](src/geometry), [src/raster/](src/raster)：16×16 亚像素精确圆角矩形与奇偶边框（128 B 栈，与画布宽度无关）；二次/三次贝塞尔曲线、非零/奇偶填充、31 层嵌套布尔裁剪树、描边转填充展开（`MITER`/`BEVEL`/`ROUND` + `BUTT`/`ROUND`/`SQUARE` + 非等比 2×2 仿射变换）与连续虚线。 |
| 着色与采样 / Paint & Sampling | [src/paint/](src/paint)：实色、线性（含斜向 2-stop 513 项预乘 LUT 单趟融合）、双圆径向、锥形（Conic，含 0° 接缝解析抗锯齿）渐变（支持 4×4 Bayer 抖动与可复用 `RomanGradientCache`）；最近邻 / 双线性 / 精确分数面积降采样 / 4×4 Mitchell-Netravali 双三次上采样；平铺图案与无漂移 3D 透视逆映射。 |
| 合成与滤镜 / Composite & Filters | [src/composite/](src/composite)：12 种 Porter–Duff、饱和加法、15 种 CSS 混合模式（含 HSL）；A8 字形着色、反相遮罩与原地 Alpha 提取；Q16 可分离卷积、透明外扩/边缘夹紧盒式模糊；SIMD 4×5 颜色矩阵；`RGB565`（含 Bayer 抖动与字节序交换）与 `RGBA8888` 行输出。 |
| 场景、并行与平台 / Scene, Parallel & SIMD | [src/scene/](src/scene), [src/platform/](src/platform)：可选保留式脏块场景层与 CSR 空间索引；无锁多线程条带切分（`roman_slice_band`/`roman_slice_clip`）；可选 2D 硬件委托钩子（`RomanAccelOps`）；AArch64/ARMv7 NEON 与 x86/x86-64 SSE2/SSSE3 加速。 |

![Roman 绘制的落日水道桥 / Sunset Aqueduct rendered by Roman](examples/aqueduct.png)

[水道桥参考图源码](examples/aqueduct.c)（固定 SHA-256 校验） · [卡片局部重绘示例](examples/card.c) · [单文件快速示例](examples/c_quickstart.c)

### 调用约定 / Calling Conventions

- **零堆分配 / Zero Heap**：Roman 内部不调用 `malloc`/`free`，所有像素缓冲、路径边表、色标表与可选 `RomanGradientCache` 均由调用方提供。
- **像素格式 / Pixel Format**：目标缓冲为本机字节序、预乘 `0xAARRGGBB`；公开实色/渐变色标输入为直通 `0xAARRGGBB`；图像源与行级合成接口使用预乘 ARGB32。
- **安全边界 / Bounds Safety**：所有入口均校验目标尺寸、行距对齐与坐标范围（`±1,048,576 px`），越界或非法参数静默返回且不写越界内存。

---

## 验证 / Verification

```sh
bash verify.sh
```

脚本仅需标准 C11 编译器（Clang）与 LLVM 工具，在 `-std=c11 -Wall -Wextra -Werror` 下执行全量验证（2026-12-30，macOS arm64 + Rosetta x86-64，Apple Clang 21.0.0）：  
*Requires only a standard C11 compiler (Clang) and LLVM binutils, running under `-std=c11 -Wall -Wextra -Werror`:*

- **[核心与穷举参考测试](tests/roman_test.c)**（Release + ASan/UBSan）：基础图形、路径、虚线、描边展开、锥形渐变、嵌套布尔裁剪、边缘夹紧模糊、面积降采样、双三次上采样、RGB565/RGBA8888，以及 512 组圆角矩形 + 256 组边框 16×16 穷举像素对照。
- **[场景与投影测试](tests/layers_test.c)**（ASan/UBSan）：保留式脏块场景、CSR 空间索引与溢出回退、混合端点、直通渐变与透视边界。
- **[平台 SIMD 与回归测试](tests/platform.c)**（ARM NEON ASan/UBSan、纯标量、x86-64 SSSE3、x86-64 纯 SSE2）：28 种合成操作、裁剪盒、缩放贴图、斜向渐变融合路径与分条一致性、3D 透视无漂移一致、滤波器、4×5 颜色矩阵、RGB565/RGBA8888、条带并行与 `RomanAccelOps` 委托回退。
- **[水道桥参考图](examples/aqueduct.c)**：Release 与 ASan/UBSan 输出逐字节一致，SHA-256 匹配固定摘要 `4daa106249f61f4c5e62f0b358aa20447ba05ee2d8dbf11096662490169c99dc`。
- **单文件与 CMake 验证**：[examples/c_quickstart.c](examples/c_quickstart.c) Debug vs Release 逐字节一致，模块化 CMake 与单文件 CMake 输出一致；Aster 集成 23/23 图形/Canvas/阴影/模糊/SVG CTest 全部通过。
- **Cortex-M4 硬浮点交叉编译**（`-Oz -Wall -Wextra -Werror -fstack-usage -ffreestanding -fno-math-errno`）：
  - 全量单文件（`dist/roman_amalgamation.c`）：`.text` **65,934 B**，`.rodata` 112 B；分支栈隔离后普通填充主栈帧 **6,008 B**（`120 + 5,888`），实色描边 **8,144 B**（`120 + 8,024`），多操作数 **2,600 B**，嵌套布尔裁剪 **3,128 B**。
  - 轻量 MCU 档位（`ROMAN_LITE`，`dist/roman_lite_amalgamation.c`）：`.text` **7,832 B**（`<= 20 KiB`），**零 `__aeabi_d*` 双精度软浮点、零 `floor`/`libm` 符号**。

---

## 许可 / License

采用 [BSD 3-Clause License](LICENSE)。  
Licensed under the [BSD 3-Clause License](LICENSE).
