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

Roman 是一套纯 C11 编写的无堆 2D 图形管线，零外部运行库依赖。调用方提供画布和工作区，Roman 负责从路径、图像、字形遮罩到最终像素的绘制和合成。[Aster 单后端构建](tests/aster/README.md)已使用这套管线，运行时无需 Cairo 和 Pixman。[Spica 实测](tests/aster/README.md#spica)提供三组二进制体积、交互帧差分及覆盖范围。

[嵌入式基准](bench/boards.md)对照 RK3506 与 ESP32-S3 上的 62 项绘制耗时、体积、堆栈与像素差异。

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

## 构建与接入

Roman 完全基于标准 C11，支持模块化源码构建与单文件发行两种方式：

- **模块化源码（默认）**：直接通过 [CMakeLists.txt](CMakeLists.txt) 或 [Roman.cmake](Roman.cmake)（`roman_attach(target)`）编译 `include/roman.h` 与 `src/**/*.c`。
- **单文件发行包（`dist/`）**：由 [scripts/dist.sh](scripts/dist.sh) 生成，只需拷贝两个文件即可嵌入任意工程：
  - `dist/roman.h` + `dist/roman_amalgamation.c`：完整 2D 引擎（自动启用 ARM NEON 或 x86/x86-64 SSE2/SSSE3）。
  - `dist/roman.h` + `dist/roman_lite_amalgamation.c`：轻量 MCU 档位（`ROMAN_LITE`，Cortex-M4 `-Oz` 下 `.text` 仅 **7,832 B**，零双精度软浮点、零 `libm`）。

```sh
# 方式 1：单文件 C11 直接编译运行示例（零外部依赖）
cc -std=c11 -O2 -Idist examples/c_quickstart.c dist/roman_amalgamation.c -lm -o quickstart
./quickstart

# 方式 2：独立 CMake 构建（add_subdirectory 后直接链接 roman）
cmake -S . -B build/standalone -DROMAN_BUILD_EXAMPLES=ON
cmake --build build/standalone
```

CMake 选项：`ROMAN_LITE=ON`（轻量 MCU 档位）、`ROMAN_ENABLE_SIMD=OFF`（强制纯标量）、`ROMAN_USE_AMALGAMATION=ON`（使用 `dist/` 单文件构建）。

集成 [Aster](https://github.com/shezw/Aster) 时，只需设置 `ASTER_ROMAN_ROOT` 指向本仓库根目录，`Roman.cmake` 会自动编译纯 C11 模块并附加到目标，无需任何额外工具链。

## 分层和分块

[同场景基准与组合绘制](bench/README.md) · [Aster 与 Spica 集成测试](tests/aster/README.md)

```mermaid
flowchart TD
    A["Aster / C11 调用方"] --> B["C 接口 · include/roman.h & src/roman.c"]
    B --> S["Scene · 可选的保留式矩形层"]
    B --> C["Canvas · 借用画布和裁剪"]
    S --> C
    S --> T["Tiles · 工作区分块"]
    B --> T
    C --> G["Geometry · 框、折线、轮廓"]
    G --> R["Raster · 覆盖率与扫描"]
    R --> P["Paint · 渐变、纹理与投影"]
    P --> M["Composite · 混合、遮罩与滤波"]
    B --> M
    M --> X["C11 标量实现"]
    M --> N["Platform · ARM NEON / x86 SSE2"]
    M --> H["Accel · 可选 2D 硬件委托钩子"]
    X --> D["调用方的 ARGB32 / RGB565 / RGBA8888 / A8 缓冲"]
    N --> D
    H --> D
```

| 层 | 源码和约定 |
|---|---|
| 公共接口 | [include/roman.h](include/roman.h) 与 [src/roman.c](src/roman.c) 提供稳定 C11 API、平台 SIMD 派发、无锁条带并行切分（`roman_slice_band`/`roman_slice_clip`）、2D 硬件委托钩子（`RomanAccelOps`）及 `ROMAN_LITE` 编译期裁剪。 |
| 几何 | [src/geometry/](src/geometry) 定义折线（[line.c](src/geometry/line.c)）、路径与二次/三次贝塞尔细分及虚线（[path.c](src/geometry/path.c)）、描边转填充展开（[stroke.c](src/geometry/stroke.c)，支持 `MITER`/`BEVEL`/`ROUND` 连接与非等比仿射笔刷）。 |
| 栅格化 | [src/raster/](src/raster) 为矩形和圆角提供 16×16 精确覆盖率（[coverage.c](src/raster/coverage.c)），通用路径走边表扫描与 31 层嵌套布尔裁剪树（[path.c](src/raster/path.c)，主分支通过 `ROMAN_NOINLINE` 隔离栈帧）。 |
| 取色 | [src/paint/](src/paint) 按设备坐标采样：线性（含斜向 2-stop 513 项预乘色表融合直写）、双圆径向、锥形（Conic）渐变（[ink.c](src/paint/ink.c)），双线性/最近邻/分数面积降采样/双三次上采样图像（[image.c](src/paint/image.c)），平铺图案（[pattern.c](src/paint/pattern.c)）与 3D 透视投影（[project.c](src/paint/project.c)）。 |
| 合成 | [src/composite/](src/composite) 实现预乘 ARGB 行内核（[argb.c](src/composite/argb.c)）、12 种 Porter–Duff 与 15 种混合模式（[blend.c](src/composite/blend.c)、[modes.c](src/composite/modes.c)）、透明外扩与边缘夹紧盒式模糊（[filter.c](src/composite/filter.c)）、4×5 颜色矩阵（[matrix.c](src/composite/matrix.c)）及 `RGB565`（含 4×4 Bayer 有序抖动）/`RGBA8888` 转换（[format.c](src/composite/format.c)）。 |
| 画布与场景 | [src/scene/](src/scene) 提供工作区分块遍历（[tiles.c](src/scene/tiles.c)）、借用画布视图（[canvas.c](src/scene/canvas.c)）及可选保留式脏块场景层与空间索引（[scene.c](src/scene/scene.c)）。 |
| 平台 SIMD | [src/platform/simd.h](src/platform/simd.h) 在小端 AArch64 / ARMv7 上调用 [neon.h](src/platform/neon.h)，在 x86 / x86-64 上调用 [sse2.h](src/platform/sse2.h)。CMake 可用 `-DROMAN_ENABLE_SIMD=OFF` 或 `-DROMAN_FORCE_SCALAR=1` 关掉 SIMD。 |

字体排版、解码、文件输出及窗口系统交给宿主。当前没有独立的 GPU、RGA 或 Xtensa 绘制内核。Spica 使用 Metal 时，Metal 负责窗口合成。

## 换色、移动和局部重绘

[卡片示例](examples/card.c)沿用 Aster W1 首张卡片的实测几何（宽 190、高 63、半径 8 的底板与徽标、进度条），演示裁剪区共享像素的整像素局部重绘并验证 60 帧与整帧重绘逐像素一致。

![Roman 绘制的落日水道桥](examples/aqueduct.png)

[水道桥示例](examples/aqueduct.c)仅使用圆角框、矩形和裁剪绘制 960×540 场景并输出 PPM，验证脚本校验其 SHA-256 摘要逐字节不变。

## 调用约定

| 项目 | 行为 |
|---|---|
| 存储 | 调用方持有可写的 `uint32_t *`，使用期间保持有效。目标为本机字节序、预乘 `0xAARRGGBB`。已有内容参与合成。 |
| 行距 | `stride` 按像素计，至少为 `width`。缓冲区至少有 `(height - 1) * stride + width` 个元素。无效目标静默忽略，不越界写入。 |
| 画色 | 公开填色接口接收直通 `0xAARRGGBB`（例如半透明红 `0x80ff0000u` 绘制到透明底后读到 `0x80800000u`），行级合成与图像源使用预乘 ARGB32。 |
| 矩形几何 | 单位为设备像素。按最近的 1/16 像素量化端点，恰好一半时取坐标较大的点。左上包含、右下排除。坐标绝对值及尺寸上限为 1,048,576 px。 |
| 圆角 | 横纵半径独立，单轴限于 0 到 2,048 px，任一轴为零即直角。相邻半径之和越界时，按最紧一边等比缩小全部圆角，向下取到 1/16 px。 |
| 圆角矩形覆盖 | 先求几何与裁剪的交，再将每像素 16 × 16 个采样中心的命中数转为 8 位覆盖率。每像素只合成一次，圆角扫描仅需 128 B 栈缓冲，与目标宽度无关。 |

核心不申请堆内存，没有全幅蒙版、全局绘制状态或逐帧缓存。

## 通用图形能力

| 环节 | Roman 提供的能力 | 调用方负责 |
|---|---|---|
| 几何与覆盖率 | 直线、二次/三次贝塞尔曲线、闭合轮廓、非零与奇偶填充、抗锯齿、31 层嵌套布尔裁剪树、描边展开（`MITER`/`BEVEL`/`ROUND` + `miter_limit` + `BUTT`/`ROUND`/`SQUARE` + 非等比 2×2 仿射变换）和连续虚线 | 场景树、坐标映射、工作区复用 |
| 取色 | 实色、线性（含斜向渐变预乘色表融合路径）/双圆径向/锥形（Conic，含 0° 接缝解析抗锯齿）渐变（支持 4×4 Bayer 抖动消色带、可复用 `RomanGradientCache`）、仿射纹理、透视逆映射、最近邻/双线性/精确分数覆盖面积降采样（`roman_draw_image_area`）/4×4 Mitchell-Netravali 双三次上采样（`roman_draw_image_cubic`）、按轴平铺 | 解码、资源缓存、颜色空间选择 |
| 合成 | 12 种 Porter–Duff 操作、饱和加法、[15 种混合模式](src/composite/modes.c)，含色相、饱和度、颜色、明度 | 确定绘制顺序和隔离组范围 |
| 遮罩与滤波 | A8 字形覆盖、遮罩着色与反相、原地提取 alpha、可分离卷积、透明外扩与边缘夹紧（`roman_filter_clamp`）盒式模糊、SIMD 加速 4 × 5 RGBA 颜色矩阵 | 字体选择和排版、滤波半径、核系数、临时缓冲 |
| 并行与交付 | 写入带行距的外部缓冲，支持局部重绘、无锁多线程条带切分（`roman_slice_band`/`roman_slice_clip`）、可选 2D 硬件委托（`RomanAccelOps`）及 `RGB565`（含 Bayer 抖动与字节序交换）/`RGBA8888` 行输出 | 线程池调度、窗口系统、屏幕提交和硬件合成 |

DOM、字体排版、窗口管理、PDF 和打印不进入像素核心。

## 验证

```sh
bash verify.sh
```

脚本仅需标准 C11 编译器（Clang）与 LLVM 尺寸检查工具，执行发布版、ASan/UBSan、样图 SHA-256 核对、ARM NEON / x86-64 SSE2+SSSE3 / x86-64 纯 SSE2 / 纯标量对照、单文件发行包生成及 Cortex-M4 交叉编译体积/栈检查。

2026-12-30，macOS arm64（含 Rosetta x86-64），Apple Clang 21.0.0，纯 C11 核心：

- [核心与穷举参考测试](tests/roman_test.c)（Release + ASan/UBSan，`-Wall -Wextra -Werror`）：覆盖基础图形、路径、虚线、二次/三次贝塞尔、描边展开、锥形渐变、嵌套布尔裁剪、边缘夹紧模糊、精确面积降采样、双三次上采样、RGB565/RGBA8888，以及 512 组 16×16 穷举子像素圆角矩形场景和 256 组边框场景。
- [场景与投影测试](tests/layers_test.c)（ASan/UBSan）：覆盖保留式场景脏块、空间索引与溢出回退、混合端点、直通渐变与透视边界。
- [平台 SIMD 与回归测试](tests/platform.c)（ARM NEON ASan/UBSan、纯标量、x86-64 SSSE3、x86-64 纯 SSE2）：验证全部 28 种合成操作、尾长/透明度、裁剪盒填充、双线性缩放贴图、渐变采样（含斜向 2-stop 线性渐变融合路径与分条一致性）、投影着色、3D 透视投影、Q16/盒式/夹紧边界模糊、4×5 颜色矩阵、RGB565/RGBA8888、无锁条带并行与 `RomanAccelOps` 委托回退。
- [水道桥参考图](examples/aqueduct.c)：Release 与 ASan/UBSan 输出逐字节一致，SHA-256 匹配固定摘要 `4daa106249f61f4c5e62f0b358aa20447ba05ee2d8dbf11096662490169c99dc`。
- [独立 C11 发行测试](examples/c_quickstart.c)：`-Wall -Wextra -Werror` 下分别以 Debug 与 `-O3 -DNDEBUG` Release 编译 `dist/roman_amalgamation.c`，渲染输出逐字节一致；模块化 CMake 与单文件 CMake 输出一致。
- Cortex-M4 硬浮点目标（`-Oz -Wall -Wextra -Werror -fstack-usage -ffreestanding -fno-math-errno`）：
  - **全量 C11 单文件**（`dist/roman_amalgamation.c`，含 `ROMAN_NOINLINE` 分支栈隔离）：`.text` **66,002 B**，`.rodata` 112 B；`roman_raster_ramp` 120 B、`raster_dispatch` 64 B，普通实色填充主栈帧 **6,008 B**（120 + 5,888），实色描边 **8,152 B**（120 + 8,032），多操作数 **2,600 B**，嵌套布尔裁剪 **3,128 B**，渐变色表路径另加 2,144 B。
  - **轻量 MCU 档位（`ROMAN_LITE`，`dist/roman_lite_amalgamation.c`）**：`.text` **7,832 B**（`<= 20 KiB`），**零 `__aeabi_d*` 双精度软浮点、零 `floor` / `libm` 符号**。

## 许可

采用 [BSD 3-Clause License](LICENSE)。
