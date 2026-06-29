# demo1 — SD 卡 / 内部 Flash 图片轮播（JPG · PNG · GIF）

基于 TuyaOpen 的 **T5AI Board + 3.5 寸屏**（ILI9488，480×320，RGB565）例程。
程序在独立线程中循环加载图片并显示到屏幕上，形成幻灯片效果；GIF 会逐帧动画播放。

**两种来源 × 三种格式**，相互解耦：

- **来源**：**SD 卡**（FATFS）或 **内部 Flash（`0x6cb000`，1 MB）**。内部 Flash 又支持
  **LittleFS**（默认，`bk_lfs_mount` 手动挂载，不改分区表）或 **裸读**（自定义 `PHTO` 索引格式）。
- **格式**：**JPG/JPEG**（tjpgd / `tal_image`）、**PNG**（内置 lodepng）、**GIF**（内置 gifdec，支持动画）。

无论哪种来源，最终都汇聚到同一个引擎 `app_photo_engine_scan_dir()`，按扩展名自动分派解码器，
统一解成 RGB565 居中刷屏，因此**两种来源都自动支持三种格式**。

> 本仓库提供**两个独立工程**：`source/embedded/`（裸 framebuffer 直刷、多图轮播，默认）与
> `source/embedded_lvgl/`（基于 LVGL、面向新手的**单图显示示例**：一种格式一个文件，
> `lv_image` + `lv_gif`）。各自编译烧录，LVGL 新手示例详见 **第 10 节**。

---

## 1. 功能概览

- 开机后打开 3.5 寸屏，挂载图片来源（SD 卡或内部 Flash）。
- 扫描根目录所有 `*.jpg` / `*.jpeg` / `*.png` / `*.gif`（大小写不敏感），逐个解码为 RGB565 并刷屏。
- 静态图（JPG/PNG）每张停留约 3 秒（`PHOTO_SLIDE_INTERVAL_MS`）；GIF 按自身帧延时动画播放一轮
  （上限 `PHOTO_GIF_PLAY_MS` / `PHOTO_GIF_MAX_FRAMES`，防止无限循环卡死轮播）。全部显示完后循环。
- 图片小于屏幕：居中显示并加黑边；大于屏幕：居中裁剪（不缩放）。
- PNG 透明通道按黑底合成；大缓冲优先使用 PSRAM。

---

## 2. 代码结构

```
demo1/
├── source/embedded/
│   ├── app_default.config            # 已启用 3.5" 屏: CONFIG_TUYA_T5AI_BOARD_LCD_35565=y
│   ├── include/
│   │   ├── app_photo_engine.h        # 共享引擎接口 (JPG/PNG/GIF 内存解码 + 扫描)
│   │   ├── app_gif.h                 # 内置 GIF 解码器接口 (移植自 gifdec, 纯内存→RGB565)
│   │   ├── app_png.h                 # 内置 PNG 解码器接口 (lodepng 封装, →RGB565)
│   │   ├── lodepng.h                 # vendored lodepng (仅解码, 去 LVGL 耦合)
│   │   └── app_photo_viewer.h        # 入口 + PHOTO_SOURCE / PHOTO_FLASH_MODE 切换宏
│   └── src/
│       ├── app_photo_engine.c        # 共享引擎: 开屏 / 按扩展名分派 JPG·PNG·GIF / 居中刷屏 / 扫描目录
│       ├── app_gif.c                 # GIF 解码: 逐帧 LZW 解码合成 RGB565 画布 (无 LVGL 依赖)
│       ├── app_png.c                 # PNG 解码: lodepng→RGBA→黑底合成→RGB565 (PSRAM 分配器)
│       ├── lodepng.c                 # vendored lodepng 实现 (仅解码器, 单独放开 -Werror)
│       ├── app_photo_sdcard.c        # 数据源: SD 卡   (DEV_SDCARD, 挂载 /sdcard)
│       ├── app_photo_flash.c         # 数据源: 内部Flash(LittleFS@0x6cb000 / 或 PHTO 裸读)
│       ├── app_photo_viewer.c        # 入口: 建线程 + 按宏分发到对应数据源
│       └── tuya_app_main.c           # 调用 board_register_hardware() + app_photo_viewer_init()
├── tools/
│   ├── mklfs/
│   │   ├── mklfs_host.c              # 主机端 LittleFS 镜像打包器源码 (用 SDK littlefs 源码编译)
│   │   └── mklfs_host                # 编译产物
│   └── mkflashimg/
│       ├── mkflashimg.c              # 主机端 PHTO 裸读镜像打包器源码 (索引头 + 图片数据拼接)
│       └── mkflashimg                # 编译产物
├── fs.bin                            # LittleFS 镜像 (PHOTO_FLASH_MODE_LFS, 烧到 0x6cb000)
└── photo.bin                         # PHTO 裸读镜像 (PHOTO_FLASH_MODE_RAW, 烧到 0x6cb000)
```

---

## 3. 切换图片来源（宏）

编辑 `source/embedded/include/app_photo_viewer.h`：

```c
#define PHOTO_SOURCE   PHOTO_SOURCE_SDCARD   // 读 SD 卡
// 或
#define PHOTO_SOURCE   PHOTO_SOURCE_FLASH    // 读内部 Flash (0x6cb000)
```

当 `PHOTO_SOURCE == PHOTO_SOURCE_FLASH` 时，再用 `PHOTO_FLASH_MODE` 选内部 Flash 的访问方式：

```c
#define PHOTO_FLASH_MODE   PHOTO_FLASH_MODE_LFS   // 默认(推荐): LittleFS, bk_lfs_mount 挂载 0x6cb000
// 或
#define PHOTO_FLASH_MODE   PHOTO_FLASH_MODE_RAW   // 裸读 PHTO 索引镜像, tkl_flash_read (无文件系统)
```

> ✅ LittleFS 模式已可用。SDK 里存在两份 littlefs 副本（`platform/.../littlefs` 磁盘 v2.0 与
> `src/tal_kv/littlefs` 磁盘 v2.1），早期同名符号在链接期 ABI 冲突会导致 `bk_lfs_mount()` 即使在
> flash 字节完全正确时也报 `Corrupted dir pair`。本工程的 `CMakeLists.txt` 参照 `your_robot_dog`
> 的做法修复了该冲突（剔除 `tal_kv` 自带 littlefs 源、撤销其 `-DLFS_CONFIG`、优先平台 littlefs 头），
> 现在 LittleFS 挂载与读取均正常。RAW 裸读模式作为不想引入文件系统时的备选。

改完需重新 `tos.py build`。

---

## 4. 图片要求

| 项目 | 要求 |
|---|---|
| 格式 | **JPEG**（真正的 JPEG 码流）、**PNG**（8-bit，含 alpha 按黑底合成）、**GIF**（87a/89a，支持动画） |
| 扩展名 | `.jpg` / `.jpeg` / `.png` / `.gif`（大小写均可，按后缀分派解码器） |
| 位置 | SD 卡放**根目录**，子目录不扫描；内部 Flash 由打包器收集 |
| 单文件大小 | ≤ 4 MB（`PHOTO_FILE_SIZE_MAX`），且解码后 RGB565 ≤ 8 MB（`PHOTO_DECODE_SIZE_MAX`） |
| 内部 Flash 总量 | 所有图片打包后须 < 1 MB（`0x6cb000` 区大小） |
| 播放顺序 | SD 卡 / LittleFS 按目录枚举顺序；PHTO 裸读按**文件名排序** |
| 动画 | GIF 逐帧按自身延时播放，单文件最多播 `PHOTO_GIF_PLAY_MS`(4s) / `PHOTO_GIF_MAX_FRAMES` 帧 |

> 改后缀**无效**：必须是对应格式的真实码流。格式互转（macOS 自带 `sips`）：
> ```bash
> sips -s format jpeg input.png  --out output.jpg   # → JPG
> sips -s format png  input.jpg  --out output.png   # → PNG
> ```
> （GIF 动画请用 ImageMagick/ffmpeg 等生成，`sips` 不产动画 GIF。）

---

## 5. 编译与烧录

先激活 SDK 环境（每个新终端都要）：

```bash
cd /Users/wuchang/TuyaOpenIDE/TuyaOpenSDK && . ./export.sh
cd /Users/wuchang/TuyaOpenIDE/projects/demo1/source/embedded
```

编译固件：

```bash
tos.py build
```

烧录固件（`/dev/cu.URT0` 按实际串口；烧录时按一下板子 RESET 进入下载模式）：

```bash
tos.py flash -p /dev/cu.URT0
```

### 5.1 用法 A — SD 卡

1. `PHOTO_SOURCE` 设为 `PHOTO_SOURCE_SDCARD`，重新编译烧录固件。
2. 把图片（JPG/PNG/GIF）拷到 **SD 卡根目录**，插卡。
3. 上电即自动轮播。

### 5.2 用法 B — 内部 Flash · LittleFS（`PHOTO_FLASH_MODE_LFS`，默认推荐）

> 本 base 工程的 `DEV_INNER_FLASH`（默认 LittleFS）实际挂的 `usr_config` 分区只有 8 KB，
> 并非 `0x6cb000` 的 1 MB 区，直接用 `tkl_fs_mount(DEV_INNER_FLASH)` 会因几何参数不符报
> `Corrupted dir pair`。本方案改为调用平台 VFS 的 `bk_lfs_mount()`，**用自定义分区描述符**
> （start=`0x6cb000`、size=1 MB、block=4096、page=256）挂载 LittleFS 到 `/photo`，
> **不修改分区表、不改 SDK**，再用文件系统接口按文件名读取 JPG。

**第 1 步：编译 LittleFS 打包器（仅首次）**

打包器直接用 SDK 的 littlefs 源码编译，保证镜像格式与设备完全一致：

> 注意：必须用设备运行时**实际链接**的那份 littlefs 源码编译。SDK 里有两份 lfs，
> 磁盘格式版本不同，链接器选用的是 `tal_kv` 那份（磁盘 v2.1）：
> - `src/tal_kv/littlefs`（磁盘 v2.1，**用这个**）
> - `platform/T5AI/.../littlefs`（磁盘 v2.0，不要用，会导致挂载 `Corrupted dir pair`）

```bash
cd /Users/wuchang/TuyaOpenIDE/projects/demo1/tools/mklfs
LFS=/Users/wuchang/TuyaOpenIDE/TuyaOpenSDK/src/tal_kv/littlefs
cc -O2 -DLFS_NO_DEBUG -DLFS_NO_WARN -DLFS_NO_ERROR -DLFS_NO_ASSERT \
   -I"$LFS" mklfs_host.c "$LFS/lfs.c" "$LFS/lfs_util.c" -o mklfs_host
```

**第 2 步：把 JPG 放进目录并打包成 1 MB LittleFS 镜像**

```bash
# 把图片(JPG/PNG/GIF)放到 source/embedded/jpg_pack_build/
cd /Users/wuchang/TuyaOpenIDE/projects/demo1/tools/mklfs
./mklfs_host \
  /Users/wuchang/TuyaOpenIDE/projects/demo1/source/embedded/jpg_pack_build \
  /Users/wuchang/TuyaOpenIDE/projects/demo1/fs.bin \
  1048576 4096 256
# 参数: <源目录> <输出> [镜像大小=1MB] [block=4096] [page=256]
```

**第 3 步：把 `fs.bin` 烧到 `0x6cb000`（单独烧，不覆盖固件）**

```bash
$OPEN_SDK_ROOT/tools/tyutool/tyutool_cli write -d t5 -p /dev/cu.URT0 \
  -s 0x6cb000 -f /Users/wuchang/TuyaOpenIDE/projects/demo1/fs.bin
```

**第 4 步：** 确认 `PHOTO_SOURCE=PHOTO_SOURCE_FLASH` 且 `PHOTO_FLASH_MODE=PHOTO_FLASH_MODE_LFS`，
重新编译烧录固件，上电即挂载 `/photo` 并轮播其中的图片（JPG/PNG/GIF）。

> 换图片：重复第 2、3 步重烧 `fs.bin` 即可，固件无需重烧。

### 5.3 用法 C — 内部 Flash · 裸读（`PHOTO_FLASH_MODE_RAW`）

> 不依赖任何文件系统：用 `tkl_flash_read()` 从 `0x6cb000` 直接读自定义 `PHTO` 索引镜像。
> 适合不想引入 LittleFS 的场景。需把 `PHOTO_FLASH_MODE` 改为 `PHOTO_FLASH_MODE_RAW`。

镜像布局（小端，偏移相对 `0x6cb000`）：

```
header : magic(u32)=0x4F544850("PHTO")  version(u32)=1  count(u32)  reserved(u32)   // 16B
table  : count × { offset(u32), size(u32) }                                          // count×8B
data   : 依次拼接的图片数据 (JPG/PNG/GIF, 设备端按文件头魔数自动识别)
```

**第 1 步：编译打包器（仅首次，已编译可跳过）**

```bash
cd /Users/wuchang/TuyaOpenIDE/projects/demo1/tools/mkflashimg
cc -O2 mkflashimg.c -o mkflashimg
```

**第 2 步：把 JPG 放进一个目录并打包**

```bash
# 把图片(JPG/PNG/GIF)放到 source/embedded/jpg_pack_build/  (RAW 模式按文件头魔数自动识别格式)
cd /Users/wuchang/TuyaOpenIDE/projects/demo1/tools/mkflashimg
./mkflashimg \
  /Users/wuchang/TuyaOpenIDE/projects/demo1/source/embedded/jpg_pack_build \
  /Users/wuchang/TuyaOpenIDE/projects/demo1/photo.bin \
  1048576
# 参数: <源目录> <输出> [区域大小=1MB]
```

**第 3 步：把 `photo.bin` 烧到 `0x6cb000`（单独烧，不覆盖固件）**

```bash
$OPEN_SDK_ROOT/tools/tyutool/tyutool_cli write -d t5 -p /dev/cu.URT0 \
  -s 0x6cb000 -f /Users/wuchang/TuyaOpenIDE/projects/demo1/photo.bin
```

**第 4 步：** `PHOTO_SOURCE` 设为 `PHOTO_SOURCE_FLASH`，重新编译烧录固件，上电即从内部 Flash 轮播。

> 换图片：重复第 2、3 步重烧 `photo.bin` 即可，固件无需重烧。

---

## 6. Flash 分区参考（T5AI / 8 MB）

| 分区 | 起始 | 大小 | 用途 |
|---|---|---|---|
| `fs` | `0x6cb000` | 1024 KB | **本例程内部 Flash 图片区** |

- LittleFS 模式：`bk_lfs_mount()` 用自定义描述符把该 1 MB 区挂到 `/photo`（不改分区表）。
- 裸读模式：`tkl_flash_read(0x6cb000 + offset, buf, size)`（绝对地址）。
- 注意：默认 `DEV_INNER_FLASH`（LittleFS）映射的 `usr_config` 在本工程仅 8 KB，不可直接用于此 1 MB 区。

---

## 7. 关键参数（`app_photo_engine` / `app_photo_viewer`）

| 宏 | 默认 | 含义 |
|---|---|---|
| `PHOTO_SOURCE` | `PHOTO_SOURCE_FLASH` | 图片来源选择（SD 卡 / 内部 Flash） |
| `PHOTO_FLASH_MODE` | `PHOTO_FLASH_MODE_LFS` | 内部 Flash 访问方式（LittleFS / 裸读 PHTO） |
| `PHOTO_SLIDE_INTERVAL_MS` | `3000` | 静态图（JPG/PNG）每张停留毫秒数 |
| `PHOTO_FILE_SIZE_MAX` | `4 MB` | 单个图片文件大小上限 |
| `PHOTO_DECODE_SIZE_MAX` | `8 MB` | 解码后 RGB565 大小上限 |
| `PHOTO_GIF_PLAY_MS` | `4000` | 单个 GIF 最长播放时长（防无限循环） |
| `PHOTO_GIF_MAX_FRAMES` | `1200` | 单个 GIF 最多播放帧数 |
| `PHOTO_GIF_MIN_DELAY_MS` | `60` | GIF 每帧最小延时（帧延时为 0 时兜底） |

---

## 8. 解码器实现要点

| 格式 | 解码器 | 来源 | 关键点 |
|---|---|---|---|
| JPG | `tal_image`（tjpgd） | SDK 自带 | `tal_image_jpeg_decode_rgb565()` 直接出 RGB565 |
| PNG | `lodepng` | 从 SDK 复制并裁剪 | 仅解码、PSRAM 分配器、解码到 RGBA 后按黑底合成 RGB565 |
| GIF | `gifdec` | 移植自 LVGL，去 LVGL 依赖 | 逐帧 LZW 解码 → RGB565 画布；按帧延时刷屏，支持动画 |

三者统一输出**小端 RGB565**，再由 `__photo_blit_center()` 居中（小图加黑边 / 大图裁剪），
并按显示设备的 `is_swap` 决定是否字节交换后 `tdl_disp_dev_flush()` 刷屏。

---

## 9. 踩坑与经验总结

> 这一节记录开发过程中实际踩到的坑与定位过程，便于复用到其它 TuyaOpen + 屏幕工程。

### 9.1 LittleFS 双副本 ABI 冲突 → `Corrupted dir pair`（最大的坑）

- **现象**：`fs.bin` 字节完全正确（已逐字节核对超级块），`bk_lfs_mount()` 仍报
  `Corrupted dir pair at {0x0, 0x1}`，挂载失败。
- **根因**：SDK 里有**两份 LittleFS 实现**：
  - `platform/T5AI/.../components/littlefs`（磁盘 v2.0）
  - `src/tal_kv/littlefs`（磁盘 v2.1）
  并且 `tal_kv` 通过目录级 `-DLFS_CONFIG=...` 改了 LittleFS 的 ABI。两份同名符号在链接期混用，
  运行时按错误的 ABI 解析结构体，于是把正确镜像误判为损坏。
- **解决**（参照 `your_robot_dog`，在本工程 `CMakeLists.txt` 实现）：
  1. 从 `tal_kv` 源里**剔除**其自带的 `littlefs/lfs.c`、`lfs_util.c`；
  2. 给 `tal_kv` 加 `-DTAL_KV_USE_PLATFORM_LITTLEFS=1`，并 `-ULFS_CONFIG` 撤销其私有 ABI 宏；
  3. 用 `target_include_directories(... BEFORE ...)` 让平台 littlefs 头优先；
  4. 提供一个空的 `include/lfs_config.h` shim 兜底。
- **经验**：链接期出现「数据明明对、运行时却报损坏」时，优先怀疑**同名库多副本 / 宏改了 ABI**。

### 9.2 诊断代码把烧入的镜像抹掉（JPG 一开始不显示的真凶）

- **现象**：烧了 JPG 的 `fs.bin`，但设备列目录只看到 `probe.txt`，没有 JPG。
- **根因**：早期为排查挂载，flash backend 里加了 `bk_vfs_mkfs`（格式化）+ selftest（写 `probe.txt`）。
  设备**一开机就把 `0x6cb000` 格式化重写**，烧进去的 JPG 被抹掉，只剩自己写的探针文件。
  （flash dump 里超级块 `revision` 高达数百，正是被反复格式化的痕迹。）
- **解决**：去掉所有格式化 / selftest，`app_photo_flash_loop()` 改为**非破坏式挂载 + 失败重试，绝不格式化**。
- **经验**：**设备端绝不要在正常流程里 `mkfs` 用户数据分区**；自检要只读。判断「镜像对不对」要看
  目录里**真实文件名 + revision**，而不只是「能不能挂上」。

### 9.3 主机打包器（mklfs_host）的坑

- **必须用设备实际链接的那份 lfs 源码编译**：要用 `src/tal_kv/littlefs`（磁盘 v2.1），
  用 `platform/.../littlefs`（v2.0）打出来的镜像设备挂不了。
- **参数是位置参数**：`./mklfs_host <源目录> <输出> [size] [block] [page]`，
  不是 `mklittlefs` 的 `-c/-b/-p/-s`。误用 flag 会报 `image_size must be a non-zero multiple of block_size`。
- **几何必须与设备一致**：`size=1MB, block=4096, page=256`，与 `__photo_flash_lfs_fill()` 完全对应。

### 9.4 GIF：不引入 LVGL

- robot_dog 的 GIF 是 `lv_gif`（建立在整套 LVGL 之上）。本工程是**裸 framebuffer**，
  为此把底层 `gifdec` 移植成**纯内存、无 LVGL 依赖、直接输出 RGB565** 的 `app_gif.c`：
  替换 `lv_mem_*` / `lv_color_*` / `LV_FS_*`，LZW 表固定 4096 项预分配避免 realloc。
- **无限循环 GIF 必须设上限**：NETSCAPE loop=0 会让 `gd_get_frame()` 永不返回 0；
  用 `PHOTO_GIF_PLAY_MS` / `PHOTO_GIF_MAX_FRAMES` 双保险，否则轮播会卡死在第一张。
- 每帧延时单位是 **1/100 s**（要 ×10 得 ms），且常见为 0，需 `PHOTO_GIF_MIN_DELAY_MS` 兜底。

### 9.5 PNG：lodepng 去 LVGL 耦合

- SDK 的 `lodepng` 是 LVGL 改过的：顶部 `#include "../../../lvgl.h"` + `#if LV_USE_PNG`，
  内部把 `memcpy/memset` 换成了 `lv_memcpy/lv_memset`。复制进工程后需：
  1. 删掉 `lvgl.h` include 与 `#if LV_USE_PNG ... #endif`；
  2. 把 `lv_memcpy/lv_memset` 还原为标准库；
  3. 配 `LODEPNG_NO_COMPILE_ENCODER/DISK/ALLOCATORS`（仅解码、不要文件 IO、自定义分配器）；
  4. 在 `app_png.c` 提供 `lodepng_malloc/realloc/free` → `tal_psram_*`（大图走 PSRAM）。
- **`-Werror` 坑**：工程全局 `-Werror`，编码器裁掉后 `lodepng_convert_rgb` 变成「未使用函数」直接报错。
  用 `set_source_files_properties(... COMPILE_OPTIONS "-Wno-error;-Wno-unused-function")` 单独给
  第三方文件放开即可，不影响自己的代码。
- **防解压炸弹**：先 `lodepng_inspect()` 只读头拿宽高校验上限，再 `lodepng_decode32()`，
  避免一个小文件声明超大尺寸把内存撑爆。

### 9.6 显示 / 杂项

- **RGB565 字节序**：所有解码器统一输出小端 RGB565，刷屏前按 `s_disp_info.is_swap` 决定是否
  `tdl_disp_dev_rgb565_swap()`；自己造 RGB565 时务必和 JPEG 路径保持同一字节序。
- **3.5 寸屏方向**：实际上报 `320x480`（旋转过），用居中 blit 自动适配，不要写死 480x320。
- **环境**：每个新终端都要先 `. ./export.sh` 才有 `tos.py`；脚本类工具需在 `source/embedded/` 下运行
  （它们靠 `app_default.config` 定位工程根）。
- **烧镜像不覆盖固件**：`fs.bin` / `photo.bin` 用 `tyutool_cli write -s 0x6cb000` **单独烧**，
  换图片只重烧这块、固件无需重烧。
- **开机自检**：`__photo_flash_dump_head()` 打印 `0x6cb000` 前 64 字节，能一眼区分
  `littlefs`（已挂载就绪）/ `PHTO`（裸读镜像）/ 全 `0xFF`（根本没烧）三种状态，定位极快。

---

## 10. LVGL 新手示例（`source/embedded_lvgl/`）

除了上面的「裸 framebuffer」版（`source/embedded/`，多图轮播），本仓库还提供一份**完全独立、
面向 LVGL UI 新手**的工程，放在 `source/embedded_lvgl/`，工程名 `demo1_lvgl`。两者互不影响、
各自编译烧录。

这份示例刻意做得**简单、好抄**：目标就是「**从 文件系统 / SD 卡 / Flash 裸读 取出一张图片，
用 LVGL 控件显示到屏幕**」。一种格式一个文件，照着改就能换成你自己的图。

### 10.1 三步流程 + 一种格式一个文件

```
读一张图到内存  ──►  按格式分派  ──►  对应示例用 LVGL 控件显示
 app_source.c       app_demo.c        example_gif/jpg/png.c
```

- **GIF** (`example_gif.c`)：最简单。`lv_gif_create()` 建容器 → `lv_gif_set_src()` 把数据源指向
  内存里的 GIF 字节 → 居中。逐帧解码、循环播放全交给 LVGL。
- **JPG** (`example_jpg.c`)：LVGL 不直接吃压缩图，先用 `tal_image` 把 JPEG 解成 RGB565，
  再 `lv_image_create()` / `lv_image_set_src()` 显示。
- **PNG** (`example_png.c`)：同理，用内置 `lodepng` 解成 RGB565（透明按黑底合成）再用 `lv_image` 显示。

### 10.2 代码结构

```
source/embedded_lvgl/
├── app_default.config        # 3.5"屏 + CONFIG_ENABLE_LIBLVGL=y + CONFIG_ENABLE_LVGL_TP=y
├── CMakeLists.txt            # 工程名 demo1_lvgl；lodepng 编译选项 + littlefs ABI 修复
├── include/
│   ├── app_demo.h            # ★配置区(选来源/选文件) + 三个示例 + 来源层声明 + DEMO_MALLOC
│   ├── app_png.h / lodepng.h # PNG 解码
│   └── lfs_config.h          # littlefs shim
└── src/
    ├── app_demo.c            # 编排：起 LVGL → 读图 → 按文件头魔数分派到 example_*
    ├── app_source.c          # 来源层：SD / LittleFS / Flash 裸读，三选一读一张图到内存
    ├── example_gif.c         # GIF 示例：lv_gif 容器 + 内存数据
    ├── example_jpg.c         # JPG 示例：tal_image 解码 RGB565 → lv_image
    ├── example_png.c         # PNG 示例：lodepng 解码 RGB565 → lv_image
    ├── app_png.c / lodepng.c # PNG 解码实现（PSRAM 分配器）
    └── tuya_app_main.c       # board_register_hardware() + app_demo_start()
```

### 10.3 怎么换成自己的图（只改 `app_demo.h` 顶部）

```c
/* 1) 图片从哪来：三选一 */
#define DEMO_SRC      DEMO_SRC_LFS      // DEMO_SRC_SDCARD / DEMO_SRC_LFS / DEMO_SRC_FLASH_RAW

/* 2) 显示哪张图（SD/LFS 用文件名；FLASH_RAW 用镜像序号 DEMO_RAW_INDEX） */
#define DEMO_FILE     "cool.gif"        // 例: "tuya.jpg" / "dinoso.png" / "angry.gif"
#define DEMO_RAW_INDEX 0
```

- 格式**不用手填**：`app_demo.c` 按文件头魔数（PNG=89 50 4E 47 / GIF="GIF" / 其余按 JPEG）
  自动分派到对应示例。所以换图基本只改 `DEMO_FILE`（和来源）即可。
- 默认配置：`DEMO_SRC_LFS` + `cool.gif`（从内部 Flash 的 LittleFS 读一张 GIF 播放）。

测试素材（任选一张验证三种格式）：`cool.gif` / `angry.gif` / `confused.gif`、`tuya.jpg` / `claude.jpg`、`dinoso.png`。

### 10.4 编译与烧录

```bash
cd /Users/wuchang/TuyaOpenIDE/TuyaOpenSDK && . ./export.sh
cd /Users/wuchang/TuyaOpenIDE/projects/demo1/source/embedded_lvgl
tos.py build
tos.py flash -p /dev/cu.URT0
```

图片镜像（SD 卡放文件 / LittleFS 的 `fs.bin` / 裸读的 `photo.bin`）的准备与烧录方式
与裸版完全相同，见第 5 节（`DEMO_SRC_LFS`↔用法 B、`DEMO_SRC_SDCARD`↔用法 A、
`DEMO_SRC_FLASH_RAW`↔用法 C）。

### 10.5 LVGL 版踩坑

- **`tuya_kconfig.h: No such file or directory`（首次最易踩）**：CMake 配置阶段用 `python` 命令
  生成该头；若机器上只有 `python3` 没有 `python`，这步会**静默失败**、头文件不生成，导致后续编译
  全军覆没。解决：保证 `python` 可用（建软链或别名），或先 `. ./export.sh` 进 venv 再 `tos.py build`；
  应急可用 SDK 的 `tools/kconfiglib/conf2h.py` 手动生成到 `.build/include/tuya_kconfig.h`。
- **所有 LVGL API 必须持锁**：`lv_obj_*` / `lv_image_*` / `lv_gif_*` 都要包在
  `lv_vendor_disp_lock()` … `lv_vendor_disp_unlock()` 之间，否则与 LVGL 渲染线程并发会崩。
- **描述符 / 像素缓冲必须常驻**：喂给 `lv_image_set_src()` 的 RGB565 缓冲、喂给 `lv_gif_set_src()`
  的 GIF 字节，在控件存活期间都不能释放——本示例只显示一张图、用 `static` 描述符 + 常驻缓冲，
  最省心。如果你要做切换/轮播，记得「先删旧控件再释放旧缓冲」，且都在锁内完成。
- **`TUYA_CALL_ERR_RETURN` 依赖 `rt`**：用这个宏的函数必须先声明 `OPERATE_RET rt = OPRT_OK;`，
  否则报 `'rt' undeclared`。
- **为什么 JPG/PNG 不直接交给 LVGL**：LVGL 自带的 JPG/PNG 解码在该 SDK 上要额外配置、内存/性能不可控；
  先解成 RGB565 再喂 `lv_image` 最省事、最可控（GIF 则用 LVGL 原生 `lv_gif` 最方便）。
