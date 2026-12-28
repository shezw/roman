# Aster 在嵌入式设备上的 Roman 与 Cairo + Pixman 对照

两台设备都编译同一份 [Aster 驱动](aster.c)。目标是 192 × 112 预乘 ARGB32 缓冲区，圆角矩形 160 × 80，半径 16。计时包含绘制请求中的清屏和提交，不含布局、屏幕传输、文件或串口输出。测试中的 `_rebuild` 每次重新构建节点及其资源。其余绘制用例复用资源。`round_build_only` 只测节点构建。

## RK3506J 测试板

**三组对照（纯 CPU 0 NEON / 默认构建 / 手写 NEON）：**
1. **纯 CPU（`-mfpu=vfpv4`，确认 0 条 NEON 指令）**：Roman 在 **55/62** 项更快（初版基线 33/62），19 项 Aster 界面场景占 **18/19**。
2. **默认构建（Roman 原生 ARMv7 NEON vs Aster 默认 Cairo）**：`c/roman.c` 与 `c/platform/neon.h` 默认启用 ARMv7 NEON，并用 `__attribute__((target("no-neon")))` 保护生成的 CX 标量代码（消除 Clang 在 Cortex-A7 上把 `Cx_RomanArcs__draw` 从 1.7 KB 膨胀到 14.7 KB 及 NEON→ARM `vmov` 停顿的反噬）。Roman 默认构建对 Aster 默认 Cairo 达成 **62/62 全胜**。
3. **满配 NEON 对照（Pixman ARM NEON 汇编 vs Roman 原生 ARMv7 NEON）**：Roman 达成 **62/62 全胜**（初版 37/62），19 项界面场景 **19/19**、16 项 CSS 混合模式 **16/16** 全部快于 Pixman ARM NEON 汇编；此前落后的 5 项均已反超：`add`（**1.23×**）、`rect`（**1.41×**）、`glyph_a8`（**1.27×**）、`glyph`（**1.03×**）、`blend_add`（**1.15×**）；`round` 升至 **2.20×**、`round_border` **2.82×**、`clip_in` **3.23×**、`in`/`out`/`dst_in`/`dst_out`/`dst_over` 升至 **1.87×–2.76×**。

单位为 ms/次。三组依次为纯 CPU（禁用 NEON）、默认 Cairo 对 Roman 原生 ARMv7 NEON、Pixman NEON 对 Roman 原生 ARMv7 NEON；比值列为同组 Cairo 用时除以 Roman 用时，大于 1 表示 Roman 更快。

| 操作 | 纯CPU Cairo | 纯CPU Roman | 纯CPU比值 | 默认 Cairo | NEON Cairo | Roman NEON | NEON比值 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 直角填充 | 0.589 | 0.301 | 1.96× | 0.557 | 0.200 | 0.142 | 1.41× |
| 实色圆角 | 1.390 | 0.366 | 3.80× | 1.324 | 0.567 | 0.257 | 2.20× |
| 圆角加边框 | 1.878 | 0.479 | 3.92× | 1.819 | 1.057 | 0.374 | 2.82× |
| 圆角裁剪图片 | 2.079 | 0.835 | 2.49× | 2.058 | 0.728 | 0.625 | 1.16× |
| 圆角图片加边框 | 2.614 | 0.977 | 2.68× | 2.598 | 1.266 | 0.762 | 1.66× |
| 阴影实色卡片，复用 | 2.915 | 1.058 | 2.75× | 2.849 | 1.499 | 0.630 | 2.38× |
| 阴影实色卡片，重建 | 33.582 | 5.230 | 6.42× | 33.151 | 31.825 | 4.435 | 7.18× |
| 阴影图片卡片，复用 | 3.639 | 1.656 | 2.20× | 3.615 | 1.694 | 1.055 | 1.61× |
| 阴影图片卡片，重建 | 34.932 | 6.301 | 5.54× | 34.495 | 32.620 | 5.308 | 6.15× |
| 整幅 source-over | 1.105 | 0.776 | 1.42× | 1.099 | 0.307 | 0.300 | 1.02× |
| 整幅 add | 0.832 | 0.754 | 1.10× | 0.831 | 0.230 | 0.186 | 1.23× |
| 分数裁剪 IN | 2.752 | 0.752 | 3.66× | 2.547 | 1.513 | 0.468 | 3.23× |
| 字形写入 ARGB | 1.104 | 0.644 | 1.71× | 1.008 | 0.308 | 0.297 | 1.03× |
| 字形写入 A8 | 1.306 | 0.410 | 3.18× | 1.353 | 0.100 | 0.079 | 1.27× |
| 水平渐变圆角 | 1.016 | 0.545 | 1.86× | 1.016 | 1.012 | 0.365 | 2.77× |
| 斜向渐变圆角 | 1.015 | 1.119 | 0.91× | 1.014 | 1.010 | 0.993 | 1.02× |
| 透明组 | 2.202 | 1.132 | 1.95× | 2.155 | 1.162 | 0.779 | 1.49× |
| 透视组 | 5.518 | 3.678 | 1.50× | 5.527 | 4.035 | 3.607 | 1.12× |
| 重复图案 | 8.071 | 3.221 | 2.51× | 8.043 | 8.043 | 3.410 | 2.36× |
| ARGB 高斯模糊 | 67.570 | 12.214 | 5.53× | 67.309 | 67.202 | 11.114 | 6.05× |
| ARGB 盒式模糊 | 12.163 | 7.206 | 1.69× | 12.305 | 12.332 | 6.891 | 1.79× |
| 背景模糊与亮度 | 59.147 | 16.801 | 3.52× | 59.458 | 57.942 | 15.110 | 3.83× |
| 颜色减淡 / 加深 | 5.85–6.76 | 3.02–4.33 | 1.56–1.94× | 5.80–6.73 | 5.86–6.73 | 2.59–3.32 | 2.03–2.27× |
| 色相 / 饱和度 / 颜色 / 明度 | 5.54–7.17 | 4.22–5.67 | 1.22–1.31× | 5.47–7.30 | 5.52–7.33 | 3.63–4.74 | 1.43–1.55× |

- **时间**　纯 CPU 组 Roman 在 55/62 项较快，默认组（Roman 自带 ARMv7 NEON vs 默认 Cairo）**62/62**，满配 NEON 组（Roman 原生 ARMv7 NEON vs Pixman ARM NEON 汇编）**62/62 全胜**。
- **画面**　全部 62 项通过与桌面一致的像素误差上限，每轮 SHA-256 严格一致；纯 CPU 与 NEON 组 62 项画面完全匹配（最大通道差 ≤ 1）。
- **堆**　实色圆角的额外峰值由 18,128 B 降为 0 B，背景滤镜从 233,904 B 降到 139,832 B。统计预热后的 Aster 分配器增量，排除已有对象、画布、栈和其他分配器。
- **程序体积**　同一套交叉工具链执行 `strip --strip-all` 后，纯 CPU 组 Cairo / Roman 为 1,226,844 / 354,340 B，NEON 组 Cairo / Roman 为 1,427,532 / 358,420 B（仍小于优化前默认构建 366,612 B）。

[62 项汇总](results/rk3506/summary.csv) · [每轮采样](results/rk3506/samples.csv) · [画面 SHA-256](results/rk3506/frames.csv) · [程序与频率记录](results/rk3506/run.txt)

### 测试条件

2026-12-28，项目记录为 RK3506J 的 TL3506-MINIEVM-NAND。Linux 6.1.99，三核 Cortex-A7，绑定 CPU 2，performance 调频策略，每轮读数 1.2 GHz。设备树兼容串为 `rockchip,rk3506b-evb1-v10`、`rockchip,rk3506`，系统没有单独确认 J 后缀。未启用 GPU 或 RGA。

Aster 图形层（6439525）、Roman（含整数 HSL/减淡/加深、全覆盖/分数裁剪快路径与原生 ARMv7 NEON）、Cairo 1.18.6、Pixman 0.46.4、Apple Clang 21，`-O3 -mcpu=cortex-a7 -mfloat-abi=hard`（纯 CPU 组追加 `-mfpu=vfpv4`，经 `arm-unknown-linux-gnueabihf-objdump` 确认双方均为 0 条 NEON 指令）。每个程序单独启动。每组 11 轮，奇偶轮对调先后。每项预热 3 次，计时 16 次，纯构建项 1,600 次，取各轮平均耗时的中位数。

**纯 CPU 组**在 CMake 与 Meson 两端同时传入 `-mfpu=vfpv4`，关闭 NEON 自动向量化与手写内核。**NEON 组**中 Roman 直接使用已合入主代码的 ARMv7 NEON（含 `platform.c` 在同块 RK3506J 上通过 28 种操作、分数裁剪、遮罩拷贝、字形遮罩、跨度填充与滤波的逐字节标量对照），Pixman 通过 [构建脚本](rk3506.py) 启用 ARM NEON 汇编。

## ESP32-S3

**优化后 19 项 Aster 界面场景 19/19 全胜、16 项 CSS 混合模式 16/16 全胜，全量 62 项领先数由 24/62 提升至 52/62，同时固件减少 68.4%、主任务峰值栈少用 14.5 KiB。**

Dew V84，ESP32-S3 rev 0.2，240 MHz，32 KiB 指令缓存，8 MiB 八线 80 MHz PSRAM。两个独立应用先后写入同一应用槽（`0x10000`）运行。每次启动后执行 5 轮，每项预热 3 次后计时 3 次，纯构建项计时 300 次，报告 5 轮中位数。单位为 ms/次，最后一列为 Cairo 用时除以 Roman 用时，大于 1 表示 Roman 更快。

| 操作 | Cairo + Pixman | Roman 基线 | Roman 优化后 | 比值 |
|---|---:|---:|---:|---:|
| 直角填充 | 5.251 | 5.216 | 5.198 | 1.01× |
| 实色圆角 | 10.244 | 5.902 | 5.887 | 1.74× |
| 圆角加边框 | 17.189 | 7.316 | 7.302 | 2.35× |
| 圆角裁剪图片 | 16.987 | 11.403 | 9.024 | 1.88× |
| 圆角图片加边框 | 24.963 | 12.899 | 10.519 | 2.37× |
| 阴影实色卡片，复用 | 23.954 | 12.767 | 12.589 | 1.90× |
| 阴影实色卡片，重建 | 198.625 | 44.606 | 44.522 | 4.46× |
| 阴影图片卡片，复用 | 31.338 | 18.291 | 15.687 | 2.00× |
| 阴影图片卡片，重建 | 214.995 | 59.336 | 56.771 | 3.79× |
| 分数裁剪 IN | 20.962 | 23.422 | 7.963 | 2.63× |
| 字形写入 A8 | 8.243 | 8.059 | 2.524 | 3.27× |
| 水平渐变圆角 | 30.839 | 9.258 | 7.460 | 4.13× |
| 斜向渐变圆角 | 30.905 | 26.597 | 10.969 | 2.82× |
| 透明组 | 22.739 | 14.329 | 14.318 | 1.59× |
| 透视组 | 43.043 | 197.727 | 35.354 | 1.22× |
| 重复图案 | 39.817 | 274.652 | 26.084 | 1.53× |
| A8 高斯模糊 | 351.903 | 24.352 | 24.827 | 14.17× |
| ARGB 高斯模糊 | 348.204 | 172.634 | 74.824 | 4.65× |
| ARGB 盒式模糊 | 145.260 | 396.567 | 119.752 | 1.21× |
| 背景模糊与亮度 | 474.423 | 167.589 | 126.687 | 3.74× |
| 强光 / 差值 / 排除混合 | 22.78–25.93 | 140.03–141.73 | 18.64–21.73 | 1.15–1.26× |
| 颜色减淡 / 加深 / 柔光 | 39.67–71.06 | 143.65–153.20 | 23.91–52.28 | 1.36–2.26× |
| 色相 / 饱和度 / 颜色 / 明度 | 37.29–54.23 | 155.04–176.23 | 30.11–38.04 | 1.24–1.43× |

- **画面与跨架构校验**　62 项全部通过与桌面一致的像素误差上限，每项 5 轮计时与 921600 波特传回帧的板端 CRC32 完全一致。
- **堆与栈**　实色圆角与圆角图片的 Aster 额外堆峰值由 17,808–18,368 B 降为 0 B，透明组由 73,296 B 降为 32,792 B，背景滤镜由 233,904 B 降为 139,832 B。在 65,536 B 主任务栈配置下，Cairo 剩余 28,540 B（峰值用栈 36,996 B，32 KiB 栈会溢出），Roman 剩余 43,084 B（峰值用栈 22,452 B）。
- **剩余 10 项落后**　均为低层全覆盖行合成或字形单步入口（`in` 0.67×、`glyph` 0.73×、`dst_out` 0.78×、`out` 0.80×、`dst_in` 0.85×、`shadow_bilinear` 0.89×、`add`/`dst_over`/`over`/`copy` 0.96×–0.99×），因 Cairo/Pixman 使用 `-O3` + Xtensa 行优化而 Roman 为 `-O2` 标量。

[62 项汇总](results/esp32s3/summary.csv) · [每轮采样](results/esp32s3/samples.csv) · [画面 SHA-256](results/esp32s3/frames.csv) · [构建与板端记录](results/esp32s3/run.txt)

| ESP32-S3，单位 B | Cairo + Pixman | Roman 优化后 |
|---|---:|---:|
| 应用镜像 `roman_bench.bin` | 1,077,248 | 339,888 |
| `.flash.text` | 906,952 | 222,144 |
| `.flash.rodata` | 83,164 | 42,268 |
| `.iram0.text` | 61,631 | 61,427 |
| `.dram0.data` | 24,068 | 12,612 |
| `.dram0.bss` | 4,736 | 2,352 |
| `.ext_ram.bss` | 452,228 | 452,228 |
| 主任务峰值用栈（65,536 B 栈） | 36,996 | 22,452 |

应用镜像减少 **737,360 B（68.4%）**。体积包含 ESP-IDF、基准和链接进来的 Aster 代码，不含引导程序、分区表和页面资源。ELF 各节取自 `xtensa-esp32s3-elf-size -A`，不能直接加总为固件大小或运行时内存。两个应用的五块 32 位缓冲区和一块字形遮罩都在外部 RAM。Roman 镜像未链接 Cairo 或 Pixman 符号。

[ESP-IDF 配置](esp32s3/sdkconfig.defaults)指定 240 MHz、32 KiB 指令缓存、80 MHz 八线 PSRAM、64 KiB 主任务栈。Aster 使用 MCU_OPTIMIZE，Xtensa GCC 14.2.0 编译应用及 Roman，优化级别 `-O2`。Cairo 和 Pixman 使用 Aster 的 `-O3` 与 Xtensa 行优化。移植时针对 Xtensa 的 `int32_t` 为 `long` 的差异，只在涉及的上游文件放宽指针类型和格式告警。编译器仍校验本机 `int` 和 `int32_t` 的宽度及对齐。

## 复测 RK3506

使用 Aster 的 Linux armhf 工具链和 Unix Makefiles。以下命令从 Roman 仓库根目录运行。先设置绝对路径 `ASTER_ROOT`、`ARMHF_TOOLCHAIN`、`ASTER_DEPENDENCY_CACHE`、`MINIZ_SOURCE`，以及一个新的 `OUT` 目录。CX 编译器按 [Roman.cmake](../Roman.cmake) 查找，独立仓库可额外指定 `-DROMAN_CXC=...` 和 `-DROMAN_RUNTIME=...`。PATH 需要包含 Clang、Meson 和 Ninja。离线环境可在配置前把 Aster 已校验的 `cairo-github.tar.gz` 和 `pixman-0.46.4.tar.xz` 放进 `$OUT/cairo/deps/cairo/`。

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
  roman=OFF
  cairo=OFF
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
```

将 `programs` 下的 `roman`、`cairo`、`fastroman`、`fastcairo` 及 [run-rk3506.sh](run-rk3506.sh) 放入板上新的临时目录，在该目录执行 `sh run-rk3506.sh 11 16`。需有 CPU 2、NEON、taskset、sha256sum 和约 25 MiB 可用空间。复制该目录的 CSV、日志、校验文件和四个帧目录至主机的 `$OUT/capture`，执行以下检查。

```sh
python3 -B bench/boards.py "$OUT/capture" "$OUT/results" --rounds 11 --neon
```

## 复测 ESP32-S3

在 ESP-IDF 5.5.5 环境下使用上面相同的 Aster 源码、依赖缓存、miniz 源码和构建工具。仅构建应用。使用独立的构建目录，避免切换后端时混用依赖。

```sh
for tag in roman cairo; do
  cmake -S bench/esp32s3 -B "$OUT/esp-$tag" -G Ninja \
    -DESP_PLATFORM=1 -DPYTHON="$IDF_PYTHON_ENV_PATH/bin/python" -DASTER_ROOT="$ASTER_ROOT" \
    -DBENCH_BACKEND="$tag" -DASTER_DEPENDENCY_CACHE="$ASTER_DEPENDENCY_CACHE" \
    -DFETCHCONTENT_SOURCE_DIR_ASTER_MINIZ_SOURCE="$MINIZ_SOURCE"
  ninja -C "$OUT/esp-$tag" app
done
```

使用带八线 PSRAM 的 Dew 测试板。写入前核对板型、分区表和当前启动槽，使用板级工具将对应的 `roman_bench.bin` 写入可用测试应用槽。采集脚本只与已启动的基准通信，不写 Flash。每个镜像从 UART0 以 115200 波特接收 `status` 和 `bench` 命令，也支持 Dew 的 `download` 命令返回下载模式。切换镜像时先完成上一组采集。

```sh
# 在对应镜像启动后分别执行
python3 bench/esp32s3/capture.py "$PORT" roman "$OUT/esp-capture" --rounds 5 --cycles 3
python3 bench/esp32s3/capture.py "$PORT" cairo "$OUT/esp-capture" --rounds 5 --cycles 3
python3 -B bench/boards.py "$OUT/esp-capture" "$OUT/esp-results" --rounds 5
```

[固件](esp32s3/main/main.c)用 `esp_timer_get_time` 计时，记录每轮输出的 CRC32。单独一次重放以 921600 波特传回原始帧。[串口采集器](esp32s3/capture.py)检查板端 CRC、收帧长度和轮次完整性。[汇总脚本](boards.py)检查各后端的 62 个用例和[与桌面相同的像素上限](pixels.py)，输出原始采样、帧摘要和中位数。仅使用 CRC 判断同一后端是否可复现，跨后端逐通道检查画面。
