# 在 Aster 中启用 Roman

Roman 单后端构建使用 CX 完成矢量绘制、Canvas 合成、图案采样、字形与阴影遮罩和模糊，无需准备、编译或链接 Pixman。Aster 负责场景、排版、解码、调度和平台。选择 Cairo 或 ThorVG 的构建仍保留各自的依赖。混合构建中的共用像素入口仍使用 Pixman，需要独立交付时请关闭另外两个软件后端。

[分层和分块](../../README.md#分层和分块) · [62 项同机性能对照](../../bench/README.md) · [25 个 CSS 效果差分](../../bench/results/css.csv)

## 构建

在 language-cx 根目录运行。两个仓库目录不同时调整 `ASTER`。构建需要已生成的宿主 `cxc2` 及 Aster 原有的依赖和工具。CMake 先用 CX 编译器生成 C，再用目标 C 工具链编译。可以用 `ROMAN_CXC` 和 `ROMAN_RUNTIME` 覆盖工具路径。

```sh
ASTER="$(cd ../aster/Aster && pwd)"
ROMAN="$PWD/libs/roman"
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

Aster 主仓开关默认关闭。在显式选择时用 `ASTER_ROMAN` 或宿主的 `--backend roman`。独立构建默认使用 Roman。可以保留 Cairo 编译选项以做同机对照。运行期间不自动换后端。提交前遍历场景，检查支持范围并申请路径和图层工作区。遇到不支持的节点会在写像素前返回 `ASTER_UNSUPPORTED`。外部逐行采样器在绘制时执行，其错误按 Aster 的 raster 接口向上传递，目标可能已有部分写入。Canvas 是独立提交，应用需要处理返回的异常。

## 核心行为

- 保留矩形、独立半径圆角框、奇偶边框和短圆头折线的直接绘制路径。复杂轮廓支持 move、line、cubic、close，按非零或奇偶规则填充。支持圆连接、平头、圆头和方头端点。折线和三次曲线能沿弧长延续虚线相位，填充与描边各自使用独立的渐变色标。
- 支持实色、线性和双圆径向渐变，支持 pad、repeat、reflect。支持仿射变换、预乘 ARGB32 图像及 Aster 的逐行采样接口。Roman 将 Aster 提供的字形覆盖率混入 A8 或 ARGB32 目标。Canvas 的 13 种操作、图案的分轴重复和有限边缘覆盖、阴影着色、Q16 小核卷积及大半径滑动窗口均由 Roman 处理。
- 单个路径裁剪支持多轮廓。裁剪区支持带独立变换的路径，以及最多 64 个简单路径的并集或交集，在子像素阶段合并。路径最多 8,192 条边，渐变最多 4,096 个色标。
- 透明组中的重叠子元素先合成，再应用一次组透明度。CSS 支持全部 15 种混合模式和 plus-lighter，内部还可用于目标擦除。普通隔离组以 128 × 64 分块，遮罩组用两块 128 × 32 存储遮罩和内容。这两种情况下每个活跃层最多申请 32 KiB 像素内存，路径工作区和场景帧另计。场景栈起始为 6 层，超过时通过 Aster 分配器增长至 257 层，含根节点。CX 核心无堆分配。
- 透视组或叶节点先在局部平面绘制，再用逆单应矩阵按行采样，单条最多 128 像素。局部源图每轴上限 4,096，四角齐次分母必须大于 0.0001。无效投影返回 `ASTER_LIMIT`。工作区不足时不会切换后端。
- 背景节点按顺序应用模糊和颜色矩阵，支持亮度、对比度、灰度、色相旋转、反色、透明度、饱和度、棕褐色。先快照取样区，再逐块读取带邻域的输入。包含背景节点的隔离组会保留整个组。清屏并局部重绘时，额外分配一幅完整 ARGB32 帧，重建未滤波的背景，只回写请求区域。800 × 480 仅这一项就要 1,536,000 B。嵌入式项目需要单独预算。
- 任意层次的混合裁剪集运算、部分尖角和斜角连接、非等比描边仍可能返回 `ASTER_UNSUPPORTED`。某一示例能运行只证明它实际提交的绘制命令通过。

## Spica

指定 `-DSPICA_USE_ROMAN=ON` 后，顶栏、标签页和菜单共享 Roman。默认仍为 Cairo。预构建模式读取 Aster 缓存，Roman 单后端不会加入旧的 Pixman 静态库。Aster 的 `runtime/image.cmake` 和 `tools/prepare_pixel_kernels.py` 仍从 Cairo 源码提取 PNG 行转换、几何和虚线辅助代码。下文所说的去依赖指不链接 libcairo，且无 Pixman 编译和链接输入。

以下命令复现带 XJS 适配的开发树配置。使用上游默认 QuickJS 时省略 ASTER_JS_ENGINE 和 ASTER_XJS_ROOT 两个参数。需要已构建的 `cxc/build/cxc2`、与当前源码一致的 [XJS 静态库](https://github.com/shezw/xjs) `projects/xjs/build/libxjs.a` 和相邻的 Aster、Spica、aster-macos-acc2d 仓库。请将下列构建目录与上面的 MCU_MINIMAL 目录分开。

```sh
ROMAN="$PWD/libs/roman"
ASTER="$(cd ../aster/Aster && pwd)"
SPICA="$(cd ../aster/Spica && pwd)"
OUT="$ROMAN/build/desktop-roman"
APP="$ROMAN/build/spica-roman"
cmake -S "$ASTER" -B "$OUT" -DCMAKE_BUILD_TYPE=Release \
  -DASTER_PROFILE=DESKTOP_FULL -DASTER_HEADLESS_ONLY=ON -DASTER_BUILD_PLAYGROUNDS=OFF \
  -DASTER_JS_ENGINE=XJS -DASTER_XJS_ROOT="$PWD/projects/xjs" \
  -DASTER_BACKEND_ROMAN=ON -DASTER_ROMAN_ROOT="$ROMAN" -DASTER_BACKEND_CAIRO=OFF \
  -DASTER_BACKEND_THORVG=OFF -DASTER_BACKEND_GPU=OFF -DMCU_OPTIMIZE=OFF \
  -DSVG_ENABLE=ON -DWEBP_ENABLE=ON -DNET_ENABLE=ON -DHTTP_ENABLE=ON -DTLS_ENABLE=ON
cmake --build "$OUT" --target aster_view_demo aster_posix_net aster_posix_storage -j 8
cmake -S "$SPICA" -B "$APP" -DCMAKE_BUILD_TYPE=Release \
  -DASTER_ROOT="$ASTER" -DASTER_BUILD_DIR="$OUT" -DSPICA_USE_ROMAN=ON
cmake --build "$APP" -j 8
ctest --test-dir "$APP" -V
python3 "$ROMAN/tests/aster/standalone.py" "$OUT" --spica-build "$APP"
"$APP/Spica" --ui "$SPICA/ui" --url spica://newtab
```

### 覆盖范围

本轮使用 Aster `8d6cc08`、Spica `80e77ea` 工作树，macOS arm64，Apple M4，Release。对照组在独立目录构建，启用 Cairo，关闭 Roman。两组都使用 XJS、DESKTOP_FULL、SVG 和相同的 Spica UI。为避免 XJS 源码与旧静态库不一致，按 XJS README 从同一份源码重建了 libxjs.a。所有比较都在本机运行。

- 原版 `spica_core_suite` 在两份构建中分别通过 CPU 和 Metal 合成测试。覆盖新建标签、挂起与恢复、透明右键菜单、关闭菜单和回收表面。Metal 在此负责窗口各层的合成，Roman 负责软件绘制。关闭菜单后两份构建的 `total_tracked` 分别为 Cairo 16.67 MiB、Roman 16.64 MiB，该数值不代表峰值或进程 RSS。
- [五帧差分](results/spica.csv)通过临时测试副本在每次成功 tick 后同步读取 960 × 640 的 CPU 帧，按行去除 padding，比较四个 8 位通道。每帧平均绝对差为 0.01350 至 0.03734，单像素任一通道差值超过 16 的有 69 至 125 个。三标签帧的最大通道差为 154。保留动态内存读数及抗锯齿差异，未要求逐像素相等。
- Aster 的 34 个示例在 [320 × 240、8 MiB](results/desktop.csv) 和 [960 × 640、16 MiB](results/desktop-wide.csv) 分别运行。每组两个后端均有 32 个首帧成功且 JS 异常数为零。`document`、`dom-attributes` 两边都出现变量未定义的 JS ReferenceError。大视口能显示 `filter-view` 下半屏的重复背景，小视口没有覆盖该命令。复测大视口时向文末的 `examples.py` 追加 `--viewport 960x640 --budget-mib 16`。
- 首帧、核心交互和图形单测不能证明任意网页都可用。当前无 Cairo 自动回退，不支持的节点可能使整次提交失败。未验证完整 WPT、长时网络浏览和嵌入式实板。

### 源码和最终体积

Cairo 的 Meson `compile_commands.json` 中有 117 个编入 libcairo 的 C 文件，共 105,284 个物理行。其中 80 个对象在 Spica 的 `__text` 留下代码，对应 75,962 行源文件。此口径包含注释、空行和同文件内被裁掉的函数，不包含头文件、Pixman 和 Aster 的 3,987 行 Cairo 适配器。Roman 有 1,769 行 CX、363 行 C 接口实现与声明、129 行 NEON 内核、1,075 行 Aster 图形适配代码。两边都排除测试和示例，Roman 不重复统计生成的 C。

| [同配置 Spica](results/spica-size.csv) | Cairo + Pixman | 旧 Roman + Pixman | Roman |
|---|---:|---:|---:|
| 可执行文件 | 8,314,488 B | 7,848,472 B | 7,467,736 B |
| strip -S -x 后 | 7,763,768 B | 7,375,528 B | 7,024,072 B |
| 整个程序的 __text | 5,694,892 B | 5,353,048 B | 5,033,876 B |
| 渲染库的 __text | 310,988 B | 23,480 B | 56,076 B |
| 后端适配文件的 __text | 64,996 B | 17,932 B | 23,504 B |
| 像素适配文件的 __text | 9,280 B | 8,900 B | 2,324 B |
| Pixman 的 __text | 348,084 B | 346,344 B | 0 B |

使用相同的 `-dead_strip` 链接参数额外生成 `-Wl,-map,app.map`，按对象汇总 `__TEXT,__text` 内保留的符号字节。渲染库统计 libcairo.a 或 roman.c.o，后端适配统计 backend_cairo.c.o 或 backend_roman.c.o，像素适配单列 cairo_pixels、pixman_pixels、pixman_pattern、pixman_mask 或 roman_pixels。核对 Roman 的链接命令、链接映射、未剥离符号和动态依赖，未发现 Pixman 或 libcairo。

旧 Roman 组复用本次 Spica 和 XJS 的对象文件，重新链接改动前的 libaster_graphics.a 和 libaster_pixman_vendor.a。替换后整程序减少 380,736 B，剥离后减少 351,456 B。[五帧直接对照](results/spica-previous.csv)合计 3,072,000 像素，原始 ARGB 字节完全一致。与 Cairo 组相比整程序减少 846,752 B，约 10.18%。场景覆盖和依赖范围不同，这些数字不能用于推算语言效率或设备帧率。

## MCU_MINIMAL 两个单后端的对照

使用 Aster 基线 `8d6cc08` 的本地工作树加本次改动，macOS arm64、Release、MCU_MINIMAL。关闭 GPU 和 ThorVG，分别只开 Roman 或 Cairo。既有工作树中涉及脚本与测试准备的改动两组共用。配置时复用本地依赖，WPT 资源服务返回 503，使用已有的 `ASTER_SKIP_WPT_PREPARE=1` 跳过 WPT 下载。未执行完整 Web 标准测试。

[34 个示例的首帧结果](results/examples.csv)在 320 × 240 和 8 MiB 预算下统计。在这里“通过”仅表示首帧返回成功且 JS 异常数为零。Cairo 和 Roman 均有 32 个通过。两边均出现异常的是 `image-formats` 和 `xml-dom`。MCU 配置关闭了 XML 和 SVG 等能力，各示例全部功能的验收需要另行进行。

上一轮失败的 `canvas-basic`、`filter-view`、`keyframes-lab`、`transform-lab` 本轮均通过。桌面版另启用 SVG 并做更大视口对照，见上方 Spica 小节。

[八个场景的原始差分](results/comparison.csv)包含 240 × 280 播放器初始页和四次独立点击、同尺寸的嵌入式工作台，以及 800 × 480 的两组卡片。播放器初始页 67,200 像素中 519 个有差异，单通道最大差 30/255，四通道绝对差平均 0.0195/255。几何采样不同，未要求逐像素等同 Cairo。交互快照会受动画时刻影响。工作台没有连接设备提供器，界面中的 NOT_FOUND 不能作为设备功能验证。256 卡片使用 16 MiB，8 MiB 的 Roman 运行在布局绘制阶段内存不足，其他七组使用 8 MiB。

| 宿主开销 | Cairo | Roman |
|---|---:|---:|
| aster_view_demo 文件 | 6,448,928 B | 5,602,032 B |
| strip -S -x 后 | 6,135,320 B | 5,395,464 B |
| Mach-O __TEXT | 5,718,016 B | 5,013,504 B |
| 播放器首屏引擎堆峰值 | 3,535,408 B | 3,505,688 B |

文件体积包含 Aster 宿主和依赖。Cairo 对照复用同机已有的 MCU_MINIMAL 构建。外部帧缓冲单列为 268,800 B，堆峰值不含进程栈、静态段、外部目标或全部宿主开销。上述结果不代表固件体积或板端峰值。Roman 单独构建的链接命令、符号和动态依赖中均未发现 Pixman、libcairo 或 ThorVG。

## 早期热绘制对照

这些计时来自早期带 Pixman 的双后端临时构建，当时还没有通用路径、渐变与分组透明度。当前版本请看[同机对照](../../bench/README.md)。

[测量插桩](results/instrumentation.patch)放在 Aster 图形提交入口，测量已经构造好的场景反复清屏和完整绘制。每个场景每个后端独立启动 10 个进程，交替先后顺序。每次预热 5 次，用进程 CPU 时钟计 7 批、每批 100 次，先取每个进程的中位数，再取 10 个进程的中位数。[560 批原始数据](results/bench.csv)。主仓未保留插桩。

| 场景 | Cairo µs | Roman µs | 耗时下降 |
|---|---:|---:|---:|
| Dew 播放器 | 222.98 | 173.77 | 22.1% |
| 嵌入式工作台 | 143.16 | 119.15 | 16.8% |
| 28 张卡片 | 571.12 | 241.27 | 57.8% |
| 256 张卡片 | 537.00 | 236.12 | 56.0% |

只画视口中的可见内容。卡片沿用 W1 的样式，使用 [独立 HTML 场景](cards.html)，不包含 XJS 基准的业务脚本。耗时未计脚本、样式、布局、场景构建、传屏。宿主调度有波动，播放器的进程中位数范围分别为 192–347 µs 和 162–254 µs，不能用这组数预测设备帧率。

## 复测

同一棵 Aster 源码另建 Cairo 对照目录，使用相同参数，改为 `ASTER_BACKEND_CAIRO=ON` 和 `ASTER_BACKEND_ROMAN=OFF`。下面变量 `CAIRO_HOST` 是该目录里的 aster_view_demo 路径，`FONT` 是本地 NotoSans-Regular.ttf。完整播放器样本位于 Aster 旁边的 sampleApps 仓库。

```sh
python3 "$ROMAN/tests/aster/compare.py" --roman "$OUT/runtime/aster_view_demo" \
  --cairo "$CAIRO_HOST" --aster "$ASTER" --font "$FONT" \
  --player "$ASTER/../sampleApps/apps/music-player/dist/react-slot-dew" --out "$OUT/compare"
python3 "$ROMAN/tests/aster/examples.py" --roman "$OUT/runtime/aster_view_demo" \
  --cairo "$CAIRO_HOST" --aster "$ASTER" --out "$OUT/compare"
```

Roman 的桌面和 MCU_MINIMAL 配置各通过 17 个 CTest，包含路径、分区绘制、合成、阴影、滤波、图案和虚线。独立实数公式对 13 种 Canvas 操作的 15,600 组输入逐通道核对，最大误差为 1/255。桌面 Cairo 对照通过 7 项图形 CTest 及 Canvas 图案和绘制用例。generated 首次渲染的分配点下限在 Roman 中为 3，Cairo 与 ThorVG 沿用 21。每次实测到的分配都会单独注入一次失败。Roman 的 CX 测试和图形适配层回归用例另经 ASan、UBSan 验证。适配层用例包含带行距的分块差分、圆角遮罩、图像缩放、勾选标记、透明叠加、重绑目标、离屏生命周期、100 层嵌套、分配失败和拒绝不支持的场景。未对整套 Aster 进行 sanitizer 构建或上板。

### CSS 对照与已知问题

[25 项 CSS 效果](../../bench/results/css.csv)通过真实 HTML 进入 Aster，逐项对照 Cairo 和未启用效果的画面。覆盖 15 种混合模式、plus-lighter、透视和 8 组背景滤镜。投影边缘采用透明的外部样本，CSS 透视样例最大通道差 15。背景滤镜各项最大通道差均不超过 8。[复测方法](../../bench/README.md#复测)。

另行执行的 `aster_css_properties` 在 MCU_MINIMAL + QuickJS 下通过 183/183。DESKTOP_FULL + XJS 的 Roman、Cairo 两个构建均在第一条 JSON 请求缺少 `valid`。使用同一测试运行时只调用 `JS_ParseJSON` 和 `JS_GetPropertyStr`，不执行 CSS 或绘制也能复现。对同一份 `{"mode":"property","property":"width","text":"0"}`，第一次读取 `mode` 和 `text` 均为 undefined，后两次正常。保留该失败，未给测试添加预热或跳过首条请求。
