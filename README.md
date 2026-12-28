<!--
    Roman · CX Language
    libs/roman/README.md    2026-12-28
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

Roman 是一套用 CX 编写的无堆 2D 图形管线。调用方提供画布和工作区，Roman 负责从路径、图像、字形遮罩到最终像素的绘制和合成。[Aster 单后端构建](tests/aster/README.md)已使用这套管线，运行时无需 Cairo 和 Pixman。[Spica 实测](tests/aster/README.md#spica)提供三组二进制体积、交互帧差分及覆盖范围。

[嵌入式基准](bench/boards.md)对照 RK3506 与 ESP32-S3 上的 62 项绘制耗时、体积、堆栈与像素差异。

```cx
import roman;

fn main() {
    u32[224 * 80] pixels;
    Roman frame;
    assert(frame.attach(pixels, 220, 80, 224), "target");

    frame.paint(0xff121417u);
    frame.rect(8, 8, 190, 63, 0xff1e232au, radius: 8);
    frame.rect(16, 59, 174, 4, 0xff3a86ffu, radius: 2);
    assert(pixels[60 * 224 + 40] == 0xff3a86ffu, "bar");
}
```

从其他 CX 工程使用时，在该工程的 `cx.toml` 的 `[dependencies]` 中加上 `roman = { path = "../../libs/roman" }`，路径按实际目录调整。单文件也可传 `-M /path/to/libs/roman/src`。

## 独立使用

从本仓库根目录运行 `cxc test . --release`。安装 [CX 工具链](https://github.com/shezw/cx_toolchain) 后，可用 `./verify.sh` 运行完整验证。脚本优先使用 CX 开发树中的编译器，也可显式传入 `CXC` 和 `ROMAN_RUNTIME`。下文的 `libs/roman` 指本仓库在 CX 开发树中的位置。

集成 [Aster](https://github.com/shezw/Aster) 时，设置 `ASTER_ROMAN_ROOT` 为本仓库根目录，`ROMAN_CXC` 指向编译器可执行文件，`ROMAN_RUNTIME` 指向包含 `cx_runtime.h` 的目录。

## 分层和分块

[同场景基准与组合绘制](bench/README.md) · [Aster 与 Spica 集成测试](tests/aster/README.md)

```mermaid
flowchart TD
    U["CX 调用方"] --> S["Scene · 可选的保留式矩形层"]
    U --> C["Canvas · 借用画布和裁剪"]
    S --> C
    A["Aster · DOM 与保留树"] --> B["C 接口 · 场景适配"]
    B --> C
    S --> T["Tiles · 工作区分块"]
    B --> T
    C --> G["Geometry · 框、折线、轮廓"]
    G --> R["Raster · 覆盖率与扫描"]
    R --> P["Paint · 渐变、纹理与投影"]
    P --> M["Composite · 混合、遮罩与滤波"]
    B --> M
    M --> X["CX 标量实现"]
    M --> N["Platform · AArch64 / ARMv7 NEON"]
    X --> D["调用方的 ARGB32 / A8 缓冲"]
    N --> D
```

| 层 | 源码和约定 |
|---|---|
| 画布 | [Canvas](src/roman/canvas.cx) 管理借用的像素、行距与裁剪。直接画图无需场景对象。 |
| 几何 | [Geometry](src/roman/geometry) 定义框、半径、轮廓、曲线细分与虚线。 |
| 栅格化 | [Raster](src/roman/raster) 为矩形和圆角提供专用覆盖率计算，通用路径走边表扫描。 |
| 取色 | [Paint](src/roman/paint) 按设备坐标采样。渐变色标用直通 ARGB，先插值再预乘。水平渐变在垂直方向复用同一色带。 |
| 合成 | [Composite](src/roman/composite) 实现 Porter–Duff、混合、遮罩、矩阵和卷积。 |
| 场景 | [Scene](src/roman/scene.cx) 管理调用方提供的矩形序列和脏块。Aster 保留自己的场景树，复用 [Tiles](src/roman/scene/tiles.cx) 的遍历算法。 |
| 平台 | [C 接口](c/roman.c) 在小端 AArch64 与 ARMv7 上对适用的行和滤波调用 [NEON](c/platform/neon.h)。尾部、其他平台和独立 CX 程序走标量。CMake 可用 `-DROMAN_ENABLE_NEON=OFF` 关掉这组内核。 |

`import roman.scene;` 可单独引入保留式矩形层。提供按绘制顺序排列的 `RomanItem[]`、每个 128 × 64 块一字节的脏标记和不透明底色。首次 `render()` 重绘全部块，`put(index, box, argb)` 标记旧框与新框，下一次 `render()` 按原顺序重画相交项并返回块数。透明色移除该项。跨过未受影响的块时跳过中间区域。[移动与遮挡测试](tests/layers_test.cx)覆盖这一行为。

Aster 的普通隔离层用 128 × 64 的像素块。带遮罩时分成两块 128 × 32，合计 32 KiB。透视要在局部空间生成源图，再按输出行逆映射。背景滤镜先保存取样范围，按块带邻域读取，避免已经处理过的像素影响下一块。两类效果都可能需要额外工作区，具体开销见[基准](bench/README.md)。

字体排版、解码、文件输出及窗口系统交给宿主。当前没有独立的 GPU、RGA 或 Xtensa 绘制内核。Spica 使用 Metal 时，Metal 负责窗口合成。

## 换色、移动和局部重绘

[卡片示例](examples/card.cx)沿用 [Aster W1 卡片样式](https://github.com/shezw/xjs/blob/main/bench/aster_rk3506_bench.c#L873)和首张卡片的实测几何，包括宽 190、高 63、半径 8 的底板以及从 x = 171.703125、y = 16.5 开始的徽标。绘制底板、徽标和进度条各一次，省略文字。以下片段把卡片从 x = 8 移到 x = 14，并切到选中配色。

```cx
Roman patch;
patch.clip_from(frame, 8, 8, 196, 63);
patch.paint(0xff121417u);
card(patch, 14, true);
```

`patch` 和 `frame` 共享像素，坐标原点相同。裁剪只取交集，父视图保持原状。整像素脏区覆盖新旧位置，先铺回背景，再复用同一绘制函数。若有其他重叠内容，调用方按原顺序重画相交内容。亚像素移动时，脏区要向外取整到整像素，避免对旧边缘重复叠色。

单独控制四角时用 48 B 的 `RomanBox`。几何和颜色分开，绘制不会改写调用方的半径。

```cx
RomanBox arch;
arch.set(20, 12, 56, 60);
arch.top_left.set(28, 22);
arch.top_right.set(28, 22);
frame.fill(arch, 0x80ff6036u);
```

![Roman 绘制的落日水道桥](examples/aqueduct.png)

[绘图源码](examples/aqueduct.cx)只用上述图元和矩形裁剪。宿主把最终像素写成 PPM，PNG 供预览。

## 调用约定

| 项目 | 行为 |
|---|---|
| 存储 | 调用方持有可写的 `u32[]`，使用期间保持有效。目标为本机字节序、预乘 `0xAARRGGBB`。已有内容参与合成。 |
| 行距 | `attach(pixels, width, height, stride_pixels)` 的行距按像素计，至少为宽度。切片至少有 `(height - 1) * stride_pixels + width` 个元素。绑定失败返回 `false`，该视图停止写入。 |
| 画色 | `paint`、`rect`、`fill` 接收直通 `0xAARRGGBB`。例如半透明红传 `0x80ff0000u`，画到透明底后读到 `0x80800000u`。三者都用 source-over，透明画色不会清空目标。 |
| 矩形几何 | 单位为设备像素。按最近的 1/16 像素量化端点，恰好一半时取坐标较大的点。左上包含、右下排除。坐标绝对值及尺寸上限为 1,048,576 px，越界或非正尺寸不绘制。 |
| 圆角 | 横纵半径独立，单轴限于 0 到 2,048 px，任一轴为零即直角。相邻半径之和越界时，按最紧一边等比缩小全部圆角，向下取到 1/16 px。 |
| 圆角矩形覆盖 | 先求几何与裁剪的交，再将每像素 16 × 16 个采样中心的命中数转为 8 位覆盖率。直边直接求交长，曲边沿椭圆移动，左右对称时只计算一侧。每像素只合成一次。 |

内联声明 `Roman frame;` 和 `RomanBox arch;` 不需要释放。核心不申请堆内存，没有全幅蒙版、全局绘制状态或逐帧缓存。圆角矩形曲边暂存 16 对左右边界，共 128 B 栈内存，与目标宽度无关。

[绘制入口](src/roman.cx) · [路径](src/roman/geometry/path.cx) · [渐变](src/roman/paint/ink.cx) · [覆盖率](src/roman/raster/coverage.cx) · [预乘与合成](src/roman/composite/argb.cx)

## 通用图形能力

同一块预乘 ARGB32 目标可以接收矢量路径、图像和字形。A8 提供独立的覆盖率。像素接口支持批量按行处理，调用方管理缓冲区有效范围、步长和生命周期。

| 环节 | Roman 提供的能力 | 调用方负责 |
|---|---|---|
| 几何与覆盖率 | 直线、三次曲线、闭合轮廓、非零与奇偶填充、抗锯齿、裁剪、圆连接、三种线帽和连续虚线 | 场景树、坐标映射、工作区复用 |
| 取色 | 实色、线性与双圆径向渐变、仿射纹理、透视逆映射、最近邻和双线性采样、按轴平铺 | 解码、资源缓存、颜色空间选择 |
| 合成 | 12 种 Porter–Duff 操作、饱和加法、[15 种混合模式](src/roman/composite/modes.cx)，含色相、饱和度、颜色、明度 | 确定绘制顺序和隔离组范围 |
| 遮罩与滤波 | A8 字形覆盖、遮罩着色与反相、原地提取 alpha、可分离卷积、滑动窗口盒式模糊、4 × 5 RGBA 颜色矩阵 | 字体选择和排版、滤波半径、核系数、临时缓冲 |
| 交付 | 写入带行距的外部缓冲，支持局部重绘 | 窗口系统、屏幕提交和硬件合成 |

`roman_composite_row` 先合成，再按裁剪覆盖率与原目标插值。例如透明源执行 COPY 时，覆盖一半的像素保留原颜色和透明度的一半。`roman_layer_row` 接收已经绘制好的隔离层，把遮罩和组透明度作用于整层，再与下层混合。重叠子元素只受一次组透明度影响。

`roman_pattern_row` 使用设备像素到单位纹理的逆变换。横向和纵向平铺可以独立开关。有限边界穿过像素时，在像素方形内裁剪并计算面积。`roman_filter` 接受相同大小、互不重叠的两个紧密缓冲，支持 A8 和四通道。核权重为总和 65,536 的非负整数，传入空核时使用滑动窗口。半径上限为 1,024，图像外取透明。分块滤波时，调用方需为每一轮滤波保留足够的邻域。

通用 2D 还需要补齐尖角和斜角连接、非等比变换下的描边、混合嵌套裁剪。面向低位宽屏幕，RGB565 的转换和抖动适合放在输出阶段。DOM、字体排版、窗口管理、PDF 和打印不进入像素核心。

[合成和遮罩](src/roman/composite/blend.cx) · [图案采样](src/roman/paint/pattern.cx) · [滤波](src/roman/composite/filter.cx) · [C 接口约定](c/roman.h)

## 验证

在 CX 工程根目录运行。编译器构建见 [CX 工具链](https://github.com/shezw/cx_toolchain)。

```sh
cxc/build/cxc2 run libs/roman --release
cxc/build/cxc2 test libs/roman
bash libs/roman/verify.sh
```

第三条使用 Clang 和 LLVM 工具，执行发布版、ASan／UBSan、无堆检查、样图核对和 Cortex-M4 交叉编译。产物在 `libs/roman/build/`，可给脚本传入其他输出目录。macOS 上用 `sips -s format png libs/roman/build/aqueduct.ppm --out libs/roman/build/aqueduct.png` 转为 PNG。

2026-12-28，macOS arm64，cxc2 v0.2，Apple Clang 21.0.0。

- [3 组场景与投影用例](tests/layers_test.cx)覆盖脏块、混合端点、渐变透明度和透明边界。另有 [NEON 对照](tests/platform.c)在 AArch64 与 ARMv7 上比较 28 种操作、不同尾长和透明度、裁剪盒填充、四点采样、Q16 卷积及盒式模糊。
- [18 组用例](tests/roman_test.cx)通过，覆盖行尾哨兵、截短缓冲、无效重绑、预乘透明叠加、分数裁剪、极值半径、图像采样、边框、折线、路径绕数、工作区不足、分区接缝、图层混合、A8、滤波、有限图案和虚线相位。
- [独立参考](tests/reference.cx)逐点判断椭圆并逐通道计算合成。固定种子 512 组，59,904 个有效像素及 13,824 个行尾位置全部匹配。另有 256 组边框用例逐个采样点判断内外轮廓，覆盖非对称圆角、分数裁剪和半透明底色。两种构建的 960 × 540 样图原始输出一致，并通过固定摘要核对。
- 单卡换色和移动连续 60 帧，局部重绘与整帧重绘逐像素一致。发布版另测 5 批，每批 20,000 次，单次更新 CPU 时间分别为 3.316、2.963、2.913、3.019、2.862 µs，中位数 2.963 µs。包含脏区计算、背景、三个图元及校验采样。未运行 Aster 框架、文字、提交或显示，不能据此推算整页加速。
- Cortex-M4 硬浮点目标，`-Oz`，单编译单元保留导出辅助函数，关闭类型表和下标检查，使用 `-fno-math-errno` 直接生成硬件开方指令。`.text` 38,930 B，`.rodata` 112 B，`.ARM.exidx` 1,952 B，`.data` 20 B。图案和虚线使用双精度坐标或相位，全量目标文件引用 `floor`、ARM 双精度运算及内存辅助函数。这些库函数的最终体积与板端耗时尚未计入。
- 仅对原圆角填充路径，按 Clang 的 `.su` 和调用指令，圆角路径 `rect → fill → draw → blend → roman_span` 栈帧合计 56 + 136 + 224 + 56 + 24 = 496 B，已含上述 128 B。此值是静态估算，不含调用方、目标像素、中断或外部运行库，尚未测板上峰值。

## 路径

```cx
RomanEdge[64] edges;
RomanPath path;
path.attach(edges);
path.move_to(4, 18);
path.cubic_to(10, 1, 32, 1, 38, 18);
path.line_to(4, 18);
path.finish(true);
assert(path.ready(), "path workspace");
frame.fill_path(path, 0xff4272ffu);
frame.stroke_path(path, 0xffffffffu, 1.5);
```

`RomanPath` 借用边数组。坐标使用设备像素。三次曲线按二阶差分细分，每轴弦误差不超过 `0.094 px`。调用 `finish()` 保留开放描边，`finish(true)` 同时闭合描边。填充自动闭合每个轮廓，默认非零绕数，`even_odd: true` 采用奇偶规则。填充在 8 × 8 子像素网格上通过活跃边交点与 O(1) 差分覆盖率累计，圆连接描边采用 4 × 4 位掩码网格。直线和曲线接缝只混合一次。

`ready()` 在路径未完成、坐标非法或边数组不足时返回 `false`。此时绘制不修改目标。存储不足时可读取 `count`，换用更大工作区重建。单路径最多 8,192 条边，超限记为 8,193。单操作数填充与多操作数复合裁剪快路径均按 256 列条带处理，Cortex-M4 验证构建中 `roman_raster` 自身静态栈帧为 2,184 B，调用者和子函数的栈空间另计。

虚线使用单独的路径工作区。先对原路径调用 `finish()`，然后用 `dashed.dash(path, &lengths[0], n, phase, scale)` 生成描边路径。线段和曲线之间延续相位，新的子路径从初始相位开始。长度表为非负的 `f64`，奇数项表重复两次作为一个周期。调用方把初始相位归一化到半开区间 [0, 周期)，并提供正的等比缩放倍数。输出仅用于描边，原路径仍可填充。

## 图像、边框、折线

图像由调用方提供预乘 ARGB32 数据。宽高和行距按像素计，末行可省略尾部填充。源和目标存储不能重叠。默认双线性采样，可传入 `nearest: true`。采样坐标相对于原始目标框计算，局部重画不会改变采样相位。

```cx
RomanImage cover;
assert(cover.attach(source, 216, 80, 216), "cover");
frame.image(cover, 12, 41, 216, 80);

RomanBox outer;
RomanBox inner;
outer.set(12, 41, 216, 80, 8);
inner.set(13, 42, 214, 78, 7);
frame.border(outer, inner, 0x80ffffffu);
```

`border` 要求内框嵌套在外框内，按奇偶规则合成一次。内框宽高非正时填满外框。共用对称轴时复用覆盖率。Cortex-M4 的 `roman_border` 静态栈帧为 632 B。对小图标可以使用 `frame.polyline(points, width, color)`。传入 `RomanPoint[]`，开放折线使用圆头和圆角连接，边缘做 4 × 4 采样。相交处和拐点只叠色一次。长折线的代价与可见包围盒面积和线段数的乘积相关。

## Aster

[构建及对照步骤](tests/aster/README.md) · [C 接口](c/roman.h) · [CX 图像采样](src/roman/paint/image.cx)

## 许可

采用 [BSD 3-Clause License](LICENSE)。
