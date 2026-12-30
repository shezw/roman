# 嵌入式实板对照（RK3506J 与 ESP32-S3）/ Embedded Board Benchmarks

两台嵌入式开发板均运行同一套 [Aster 62 项驱动](aster.c)（`192 × 112` 预乘 ARGB32，圆角框 `160 × 80`，半径 `16`），并补充了真实 Aster 项目应用实测（RK3506J 6 款动态 UI 应用、ESP32-S3 Dew 1.69" 音乐播放器）。计时仅计渲染与提交，不含布局、传输或串口输出。

*Both embedded boards run the same [62-op Aster driver](aster.c) (`192 × 112` premultiplied ARGB32, `160 × 80` rounded box `r=16`), alongside full Aster application benchmarks (6 dynamic UI apps on RK3506J and the 1.69" Dew Music Player on ESP32-S3). Micro-benchmark timings measure pure render + submit without layout or I/O.*

---

## 1. RK3506J（3× Cortex-A7 @ 1.2 GHz）

### 1.1 62 项底层图形基准（三组全胜）/ 62-Op Graphics Suite (All 3 Tiers 62/62)

1. **纯 CPU（`-mfpu=vfpv4`，0 条 NEON 指令）/ Pure CPU (0 NEON)**：**62/62 全胜**，几何均值 **2.29×**，总耗时 **131.37 vs 462.83 ms (3.52×)**。
2. **默认构建（Roman 原生 ARMv7 NEON vs 默认 Cairo）/ Default Build**：**62/62 全胜**，几何均值 **3.64×**，总耗时 **107.53 vs 457.80 ms (4.26×)**。`src/roman.c` 与 `src/platform/neon.h` 默认开启 ARMv7 NEON，并用 `__attribute__((target("no-neon")))` 保护 `src/raster/coverage.c` 中的标量圆角扫描，避免 Cortex-A7 代码膨胀与 `vmov` 停顿。
3. **满配 NEON 对照（Roman ARMv7 NEON vs Pixman ARM NEON 汇编）/ Full NEON vs Pixman NEON**：**62/62 全胜**，几何均值 **2.72×**，总耗时 **107.53 vs 431.96 ms (4.02×)**。

单位为 ms/次，比值 = 同组 Cairo / Roman（>1 表示 Roman 更快）。完整明细见 [results/rk3506/summary.csv](results/rk3506/summary.csv) · [samples.csv](results/rk3506/samples.csv) · [frames.csv](results/rk3506/frames.csv) · [run.txt](results/rk3506/run.txt)。  
*Units in ms/op; ratio = Cairo / Roman (>1 means Roman is faster).*

| 操作 / Operation | 纯CPU Cairo | 纯CPU Roman | 纯CPU比值 | 默认 Cairo | NEON Cairo | Roman NEON | NEON比值 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 直角填充 `rect` | 0.586 | **0.298** | **1.97×** | 0.557 | 0.204 | **0.142** | **1.44×** |
| 实色圆角 `round` | 1.388 | **0.366** | **3.80×** | 1.324 | 0.569 | **0.258** | **2.21×** |
| 圆角加边框 `round_border` | 1.879 | **0.477** | **3.94×** | 1.819 | 1.060 | **0.375** | **2.83×** |
| 圆角裁剪图片 `round_photo` | 2.076 | **0.836** | **2.48×** | 2.058 | 0.727 | **0.616** | **1.18×** |
| 圆角图片加边框 `round_photo_border` | 2.610 | **0.972** | **2.69×** | 2.598 | 1.268 | **0.746** | **1.70×** |
| 阴影实色卡片（复用 / 重建） | 2.910 / 33.73 | **1.061 / 5.23** | **2.74× / 6.45×** | 2.849 / 33.15 | 1.501 / 31.84 | **0.630 / 4.43** | **2.38× / 7.19×** |
| 阴影图片卡片（复用 / 重建） | 3.637 / 35.12 | **1.645 / 6.28** | **2.21× / 5.60×** | 3.615 / 34.50 | 1.693 / 32.64 | **1.040 / 5.29** | **1.63× / 6.18×** |
| 整幅 `over` / `add` / `copy` | 1.10 / 0.83 / 0.115 | **0.78 / 0.70 / 0.101** | **1.15–1.41×** | 1.10 / 0.83 / 0.150 | 0.305 / 0.230 / 0.134 | **0.279 / 0.171 / 0.120** | **1.09–1.35×** |
| 分数裁剪 `clip_in` | 2.748 | **0.751** | **3.66×** | 2.547 | 1.516 | **0.479** | **3.17×** |
| 字形 ARGB / A8 | 1.101 / 1.307 | **0.644 / 0.409** | **1.71× / 3.19×** | 1.008 / 1.353 | 0.305 / 0.101 | **0.298 / 0.079** | **1.02× / 1.27×** |
| 阴影双线性着色 `shadow_bilinear` | 2.681 | **1.289** | **2.08×** | 2.679 | 2.689 | **1.234** | **2.18×** |
| 水平 / 斜向渐变圆角 | 1.012 / 1.011 | **0.545 / 0.954** | **1.86× / 1.06×** | 1.016 / 1.014 | 1.021 / 1.019 | **0.363 / 0.851** | **2.81× / 1.20×** |
| 透明组 / 透视组 | 2.203 / 5.521 | **1.134 / 3.665** | **1.94× / 1.51×** | 2.155 / 5.527 | 1.160 / 4.036 | **0.789 / 3.622** | **1.47× / 1.11×** |
| 高斯 / 盒式 / 背景模糊 | 68.3 / 12.1 / 59.8 | **12.2 / 7.2 / 16.8** | **1.68–5.59×** | 67.3 / 12.3 / 59.5 | 67.2 / 12.4 / 57.9 | **11.1 / 6.9 / 15.1** | **1.80–6.05×** |
| 混合模式（正片叠底～明度） | 1.97–7.17 | **1.15–4.74** | **1.32–2.65×** | 1.95–7.30 | 1.94–7.34 | **0.50–4.45** | **1.56–5.06×** |
| **62 项总耗时 / 62-Op Total** | **462.83 ms** | **131.37 ms** | **3.52× (2.29× GM)** | **457.80 ms** | **431.96 ms** | **107.53 ms** | **4.02× (2.72× GM)** |

- **体积与堆 / Binary & Heap**：`strip --strip-all` 后纯 CPU 组 Cairo / Roman 为 `1,226,844 / 358,440 B`，NEON 组为 `1,427,532 / 362,520 B`；单图混合组额外堆增均为 **0 B**（Cairo 约 86 KB），背景滤镜由 233,904 B 降为 **139,832 B**。

### 1.2 RK3506J 项目实战：6 款 Aster 动态 UI 应用（1T 与 3T）/ 6 Real Aster UI Apps (1T & 3T)

同一套 `QuickJS + Aster`，3 核下 Roman 通过无锁条带并行进一步拉开差距（Cairo 主路径为单线程有状态管线）：  
*Same `QuickJS + Aster` stack; Roman scales across 3 Cortex-A7 cores via lock-free strip partitioning while Cairo's stateful pipeline remains largely single-threaded:*

| 应用 / App (Resolution) | Roman 1T (`rend` / FPS) | **Roman 3T (`rend` / FPS)** | Cairo 1T (`rend` / FPS) | Cairo 3T (`rend` / FPS) | 3T 收益 / Gain |
|---|---|---|---|---|---|
| `kiosk-react` (1024×600) | 18.26 ms / 25.5 | **13.24 ms / 31.2 FPS** | 20.92 ms / 24.6 | 21.21 ms / 24.5 FPS | **`rend` 1.60×, FPS +27.3%** |
| `kiosk-vue` (1280×720) | 15.45 ms / 27.4 | **13.49 ms / 30.6 FPS** | 19.60 ms / 25.0 | 19.51 ms / 25.5 FPS | **`rend` 1.45×, FPS +20.0%** |
| `raf-ui-cards` (800×480) | 25.14 ms / 15.5 | **25.04 ms / 15.5 FPS** | 48.96 ms / 11.2 | 49.50 ms / 11.2 FPS | **`rend` 1.98×, FPS +38.4%** |
| `raf-canvas` (800×480) | 4.55 ms / 32.6 | **3.45 ms / 43.8 FPS** | 7.29 ms / 34.9 | 4.80 ms / 38.4 FPS | **`rend` 1.39×, FPS +14.1%** |
| `keyframes-lab` (800×480) | 8.18 ms / 60.2 | **7.58 ms / 60.0 FPS** | 11.24 ms / 60.0 | 11.29 ms / 60.0 FPS | **`rend` 1.49× (60 FPS)** |
| `ai-pet-vue` (240×280) | 0.74 ms / ff 82.7 ms | **0.72 ms / ff 78.2 ms** | 1.07 ms / ff 94.9 ms | 1.07 ms / ff 95.3 ms | **`rend` 1.49×, ff −17.9%** |

---

## 2. ESP32-S3（VaporKit Dew V84，240 MHz，8 MiB OPI PSRAM）

### 2.1 62 项底层图形基准（纯 C11 Roman vs Cairo + Pixman & ThorVG 1.1.2）/ 62-Op Suite

硬件条件：ESP32-S3 rev 0.2，240 MHz，32 KiB I-Cache，8 MiB 80 MHz 八线 PSRAM，ESP-IDF 5.5.5，Xtensa GCC 14.2.0。5 轮 × 3 次中位数（纯构建项 300 次），所有帧经板端 CRC32 校验。  
*ESP32-S3 rev 0.2 @ 240 MHz, 32 KiB I-Cache, 8 MiB 80 MHz OPI PSRAM, ESP-IDF 5.5.5, Xtensa GCC 14.2.0. Median of 5 rounds × 3 cycles, all frames verified by on-board CRC32.*

- **vs Cairo + Pixman（`-O3` + `--xtensa-rows`，62 项）**：纯 C11 Roman 几何均值 **2.12×**，总耗时 **1,079.04 ms vs 3,178.99 ms (2.95×)**；60/62 胜出（`copy` 0.08% 持平）；斜向线性渐变 `gradient` 从 10.64 ms 降至 **8.20 ms（3.77× Cairo）**。完整历史基线见 [results/esp32s3/summary.csv](results/esp32s3/summary.csv)。
- **vs ThorVG 1.1.2（44 项有效可比）**：纯 C11 Roman **39/44 胜出**，几何均值 **1.66×**，总耗时 **696.84 ms vs 1,916.66 ms (2.75×)**；斜向渐变 `gradient` 反超 ThorVG（**8.20 vs 8.27 ms**）；固件体积 **427 KiB vs 771 KiB**，峰值主栈 **22.7 KiB vs 27.5 KiB**。

| 操作 / Operation | Cairo + Pixman (ms) | ThorVG 1.1.2 (ms) | **纯 C11 Roman (ms)** | vs Cairo | vs ThorVG |
|---|---:|---:|---:|---:|---:|
| 直角填充 `rect` | 5.251 | 6.486 | **4.493** | **1.17×** | **1.44×** |
| 实色圆角 `round` | 10.244 | 6.482 | **4.823** | **2.12×** | **1.34×** |
| 圆角加边框 `round_border` | 17.189 | 6.569 | **5.448** | **3.16×** | **1.21×** |
| 阴影实色卡片（复用 / 重建） | 23.95 / 198.63 | 10.77 / 189.20 | **10.63 / 42.72** | **2.25× / 4.65×** | **1.01× / 4.43×** |
| 水平渐变圆角 `round_gradient_x` | 30.839 | 8.274 | **6.770** | **4.56×** | **1.22×** |
| 斜向渐变圆角 `gradient` (2-stop) | 30.905 | 8.273 | **8.199** | **3.77×** | **1.01×** |
| 透明组 `group` | 22.739 | 11.352 | **10.226** | **2.22×** | **1.11×** |
| 整幅 `over` / `in` / `out` | 6.92 / 4.59 / 5.50 | 6.95 / 4.80 / 5.92 | **6.38 / 4.49 / 4.59** | **1.02–1.20×** | **1.07–1.29×** |
| 字形 A8 `glyph_a8` | 8.243 | 8.308 | **2.162** | **3.81×** | **3.84×** |
| 阴影双线性着色 `shadow_bilinear` | 17.187 | 17.597 | **8.913** | **1.93×** | **1.97×** |
| ARGB 高斯模糊 `gaussian_argb` | 348.204 | 348.234 | **74.823** | **4.65×** | **4.65×** |
| 背景模糊与亮度 `backdrop` | 474.423 | — (ignored) | **84.105** | **5.64×** | — |
| **应用镜像 / 主任务峰值栈** | **1,052 KiB / 36.1 KiB** | **771 KiB / 27.5 KiB** | **427 KiB / 22.7 KiB** | **−59.4% / −13.4 KiB** | **−44.6% / −4.8 KiB** |

### 2.2 ESP32-S3 项目实战：Dew 1.69" 音乐播放器（240×280，Roman vs ThorVG 1.1.2）

同款 `music-player/dist/react-slot` 应用、3 轮自动化交互采集（7/7 场景 Roman 全部领先）：  
*Same `music-player/dist/react-slot` application, 3-round automated interaction test (Roman wins 7/7 scenes):*

| 真实 UI 场景 / Real UI Scene | Roman `draw` | ThorVG `draw` | 绘制领先 | Roman `rAF` | ThorVG `rAF` |
|---|---:|---:|---:|---:|---:|
| 冷启动首帧 / Cold first frame | **98.16 ms** | 117.53 ms | **1.20×** | — | — |
| 整屏背景切换 / Full redraw (36 f) | **49.38 ms** | 56.42 ms | **1.14×** | **107.70 ms** | 114.70 ms |
| 播放页 → 曲库 / To library (1st f) | **82.74 ms** | 104.66 ms | **1.26×** | **306.56 ms** | 329.38 ms |
| 曲库 → 播放页 / To player (1st f) | **71.57 ms** | 87.69 ms | **1.23×** | **302.91 ms** | 319.74 ms |
| 封面水平平移 / Cover slide (36 f) | **19.37 ms** | 23.01 ms | **1.19×** | **83.78 ms** | 86.91 ms |
| 封面透明度渐变 / Cover fade (36 f) | **19.19 ms** | 26.39 ms | **1.38×** | **82.56 ms** | 89.61 ms |
| 进度条 `scaleX` / Progress bar (36 f) | **37.87 ms** | 47.48 ms | **1.25×** | **103.67 ms** | 113.10 ms |
| **固件 / Aster 峰值 RAM** | **4.65 MiB / 2,850,524 B** | 4.98 MiB / 2,960,323 B | **−346 KiB / −107 KiB** | — | — |

---

## 3. 复测命令 / Reproduction

### RK3506J

设置绝对路径 `ASTER_ROOT`、`ARMHF_TOOLCHAIN`、`ASTER_DEPENDENCY_CACHE`、`MINIZ_SOURCE` 及输出目录 `OUT`（纯 C11 核心无需 CX 编译器）：  
*Set absolute paths for `ASTER_ROOT`, `ARMHF_TOOLCHAIN`, `ASTER_DEPENDENCY_CACHE`, `MINIZ_SOURCE`, and `OUT` (pure C11 core requires no CX compiler):*

```sh
export ARMHF_TOOLCHAIN ASTER_SKIP_WPT_PREPARE=1
FB="$ASTER_ROOT/../satellite/linux-fbdev"
TRIPLE=arm-unknown-linux-gnueabihf
mkdir -p "$OUT"
sed "s|@CMAKE_C_COMPILER@|$(command -v clang)|g
     s|@CMAKE_C_COMPILER_TARGET@|$TRIPLE|g
     s|@CMAKE_SYSROOT@|$ARMHF_TOOLCHAIN/$TRIPLE/sysroot|g
     s|@CMAKE_C_COMPILER_EXTERNAL_TOOLCHAIN@|$ARMHF_TOOLCHAIN|g
     s|@CMAKE_AR@|$ARMHF_TOOLCHAIN/bin/$TRIPLE-ar|g
     s|@CMAKE_STRIP@|$ARMHF_TOOLCHAIN/bin/$TRIPLE-strip|g" \
    "$FB/armhf-meson.ini.in" > "$OUT/arm.ini"
for tag in cairo roman; do
  roman=OFF; cairo=OFF
  if [ "$tag" = roman ]; then roman=ON; else cairo=ON; fi
  cmake -S "$ASTER_ROOT" -B "$OUT/$tag" -G "Unix Makefiles" \
    -DCMAKE_TOOLCHAIN_FILE="$FB/armhf-clang.cmake" -DASTER_CAIRO_MESON_CROSS_FILE="$OUT/arm.ini" \
    -DCMAKE_BUILD_TYPE=Release -DASTER_PROFILE=DESKTOP_FULL -DASTER_HEADLESS_ONLY=ON \
    -DASTER_BUILD_DOCUMENT=OFF -DASTER_SYSTEM_BUILD_TOOLS=ON -DASTER_BUILD_PLAYGROUNDS=OFF \
    -DASTER_ROMAN_ROOT="$PWD" -DASTER_BACKEND_ROMAN="$roman" -DASTER_BACKEND_CAIRO="$cairo" \
    -DASTER_BACKEND_THORVG=OFF -DASTER_BACKEND_GPU=OFF -DMCU_OPTIMIZE=OFF \
    -DNET_ENABLE=OFF -DHTTP_ENABLE=OFF -DTLS_ENABLE=OFF -DWEBP_ENABLE=OFF -DSVG_ENABLE=OFF \
    -DASTER_DEPENDENCY_CACHE="$ASTER_DEPENDENCY_CACHE" -DFETCHCONTENT_SOURCE_DIR_ASTER_MINIZ_SOURCE="$MINIZ_SOURCE"
  cmake --build "$OUT/$tag" --target aster_graphics_test -j 6
done
python3 -B bench/rk3506.py --aster "$ASTER_ROOT" --cairo "$OUT/cairo" --roman "$OUT/roman" \
  --meson-cross "$OUT/arm.ini" --out "$OUT/programs"
# 将 programs/{roman,cairo,fastroman,fastcairo} 与 bench/run-rk3506.sh 拷至板端运行 `sh run-rk3506.sh 11 16`
# Copy binaries & run-rk3506.sh to the board, run `sh run-rk3506.sh 11 16`, then summarize:
python3 -B bench/boards.py "$OUT/capture" "$OUT/results" --rounds 11 --neon
```

### ESP32-S3

```sh
for tag in roman cairo; do
  cmake -S bench/esp32s3 -B "$OUT/esp-$tag" -G Ninja \
    -DESP_PLATFORM=1 -DPYTHON="$IDF_PYTHON_ENV_PATH/bin/python" -DASTER_ROOT="$ASTER_ROOT" \
    -DBENCH_BACKEND="$tag" -DASTER_DEPENDENCY_CACHE="$ASTER_DEPENDENCY_CACHE" \
    -DFETCHCONTENT_SOURCE_DIR_ASTER_MINIZ_SOURCE="$MINIZ_SOURCE"
  ninja -C "$OUT/esp-$tag" app
done
# 烧录对应固件后依次采集 / After flashing each image, capture and verify:
python3 bench/esp32s3/capture.py "$PORT" roman "$OUT/esp-capture" --rounds 5 --cycles 3
python3 bench/esp32s3/capture.py "$PORT" cairo "$OUT/esp-capture" --rounds 5 --cycles 3
python3 -B bench/boards.py "$OUT/esp-capture" "$OUT/esp-results" --rounds 5
```
