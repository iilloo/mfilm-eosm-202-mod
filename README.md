# M-Film 0.3.0 — Canon EOS M (M1, 2.0.2) 二次修改版

> **声明**：本项目是对开源项目 [M-Film (`HNGSeries/mfilm-canon-film-simulation`)](https://github.com/HNGSeries/mfilm-canon-film-simulation) **v0.3.0（基线提交 `34925fd`）** 的**二次修改版（二次魔改）**，专门面向 **Canon EOS M（一代，官方固件 2.0.2，DIGIC 5 平台）** 进行深度底层适配、显示管线重写与交互体验优化，采用 Magic Lantern Core 内置模式编译（`CONFIG_MODULES=n`，ARM GCC 14 `FATAL_WARNINGS=y` 零警告）。

- **当前版本提交**：`3254fa4`（分支 `eosm-0.3.0-mod`，累计 44 项实机验证提交）
- **目标机型与固件**：Canon EOS M (M1)，官方固件 `2.0.2`
- **固件产物校验（`autoexec.bin`）**：
  - 大小：`603,232` bytes（`589 KB`）
  - SHA-256：`eecfa36b0afe4ea5d723e2193f8b675cee5ea6819a662c244bf308525029921c`

---

> 原版项目英文说明请见 [README_UPSTREAM.md](README_UPSTREAM.md)。

## 一、魔改目的（Why）

原版 M-Film 0.3.0 在 EOS M（2.0.2）上运行良好，但在日常把玩与长期主力拍摄中仍存在若干硬件特性与交互体验痛点：

1. **切屏撕裂、黑屏不同步与偶发花屏**：EOS M 的 DIGIC 5 显示控制器采用双 Bank 调色板与双显存缓冲，直接写硬件寄存器或锁存顺序不当会导致水平撕裂、半屏残留、退出/半按快门时闪出错误调色板（花屏）。
2. **未冲洗胶卷无法在 M-Film 内流畅回放**：拍摄尚未冲洗的胶卷（CR2）时切回佳能原生回放会破坏沉浸感；直接解码 CR2 预览又面临色彩断层、首次进大图慢、左右切图卡顿的问题。
3. **开关机、休眠唤醒与伸缩镜头体验割裂**：冷开机易闪出佳能原生 LiveView/`Av` 界面或灰蓝屏；EF-M 11-22mm / 15-45mm 伸缩镜头未展开时易闪出佳能原生弹窗；关机传感器清洁与低电/没电开机时存在画面遮挡风险。
4. **手动对焦、EF/EF-S 转接镜头与取景辅助需求**：缺少针对 EOS M 原生对焦模式（AF / MF / AF+MF）的深度联动，以及低延迟、不闪烁的实时取景峰值对焦（含彩色与黑白风格）。
5. **自定义功能中文/多语言覆盖不全**：新增功能与提示需要完整的简体/繁体中文与多语言本地化支持。

---

## 二、魔改内容总览（What）

### 1. DIGIC 5 显示管线与切屏过渡重写（无撕裂、无花屏）
- **真硬件双缓冲 + 双 Bank 调色板 VBlank 原子锁存**：彻底消除实时取景 ↔ 主菜单 / 胶卷架 / 暗房 / 回放切换时的水平撕裂与 40 ms 超时卡顿。
- **消除偶发花屏**：修复退出 Film OS 时显存切回早于全黑锁存、`real/idle` 显存对调错位以及快门/REC 按键线程与 UI 线程并发抢写调色板寄存器导致的偶发花屏。
- **平滑淡入淡出调优**：
  - 实时取景 ↔ 黑屏采用 **5 步 VBlank 同步渐变**（约 160–180 ms）。
  - UI 进出（`ENTER_LEN` / `LEAVE_LEN = 160 ms`）与回放照片切换（`FLIP_FADE_MS = 120 ms`）增加首帧 `dt` 限幅，避免绘制或读卡耗时吞掉渐变帧。
  - 关闭淡入淡出时单帧原子切屏，无拖泥带水。

### 2. 未冲洗胶卷（CR2）沉浸式回放与全链路提速
- **支持在 M-Film Prints 界面直接预览未冲洗胶卷**：保留 `PLAY` 仅看成片开关，同时提供完整的未冲洗整卷缩略图页（Contact Sheet）与单张大图浏览，无需切回佳能原生回放。
- **12-bit 线性 → sRGB 无断层色彩管线**：预计算 12-bit sRGB 查找表并跳过佳能 CR2 IFD2 第 0 行亮校准条，彻底消除暗部/过渡色阶断层。
- **多层缓存与后台预取提速**：
  - 同卷无变化再次进入相册直接复用内存卷列表缓存（跳过约 350–400 ms 的 `fos_lab_scan()`），并在暗房冲洗完成后自动失效。
  - 未冲洗整卷缩略图页使用 **345 KB 滚动磁盘缓存**（`ML/DARKROOM/RAWSHEET.BIN`，带魔数 + 卷号 + 张数校验，拍新照片自动失效，不改动 `DCIM/`），二次进相册约 30 ms 秒开。
  - 大图内存缓存扩至 **12 槽**，结合激进的后台增量预取（缩略图页预取当前及相邻帧，大图页沿翻页方向预取后续 2 帧 + 前 1 帧）与 8-word 突发拷贝、4×4 中位切分采样，显著降低切图等待。

### 3. 实时取景、对焦模式与超低延迟峰值对焦
- **原生 EOS M 对焦模式联动**：接入 EOS M 2.0.2 原生 EF-M 对焦模式属性（`0x8004004A`），支持 AF / MF / AF+MF；转接 EF/EF-S 镜头时自动同步物理 AF/MF 拨杆（`PROP_AF_MODE`）并防止半按快门时误降级，同时在 Q.MENU 与设置中锁定跟随物理开关。
- **实时取景 2×2 脏像素峰值对焦（~2–3 ms/帧）**：移植并重构 ML 原生 `D2xy + dirty_pixels` 算法，采用双缓冲差分绘制，彻底消除未缓存显存扫描卡顿与闪烁；支持**锐利彩色**与**徕卡黑白（硬件单色）**两种风格，排除对焦框区域避免遮挡绿框确认，并移入子菜单方便管理。
- **对焦框绿框锁定与按键体验修复**：修复对焦框状态异常、抑制误触发 `0x54` 胶卷架弹窗，并优化自定义 HUD 与 Q.MENU 交互。

### 4. 开关机幕布、伸缩镜头、休眠唤醒与电池安全保护
- **两阶段无闪烁开机幕布（`filmhook.c`）**：Stage A 纯内存截停佳能前台缓冲并黑屏填充（零 DispDev MMIO 写入，彻底规避开机灰蓝屏与佳能 `Av` 闪现），Stage B 待 LCD 初始化稳定后再接管调色板并绘制 M-Film 启动进度界面。
- **伸缩镜头提示优化**：EF-M 伸缩镜头收回开机时平滑进入 M-Film `EXTEND LENS` 提示，不闪现佳能原生弹窗，展开后快速平滑淡入实时取景与 HUD。
- **休眠唤醒与关机传感器清洁保护**：修复休眠后按快门唤醒误进胶卷架、非关机退出黑屏等问题；关机时在 0 ms 放行佳能前台并保留 `idle` 显存，确保佳能原生“传感器清洁”提示完整显示，零绿色闪屏、零峰值残留。
- **低电与没电开机安全机制**：
  - 支持 3 档电池百分比显示与可开关的低电 HUD 提示（`bars == 0` 持续 2 秒自动保存配置、放行省电并弹出本地化关机提示）。
  - 精准识别 EOS M 电池耗尽状态（`battery_level_bars == 3` 或 `CURRENT_GUI_MODE == 35`）：开机幕布与启动任务实时检测，一旦命中立即清空显存、恢复佳能调色板并强制重绘（`canon_gui_enable_front_buffer(1)` + `redraw()`）让出屏幕给佳能原生“请更换电池”弹窗，持续 4 秒后自动触发 `PROP_ICU_AUTO_POWEROFF = 0` 安全关机。

### 5. 多语言与本地化
- 补全 60 条 EOS M 自定义界面与提示文案的完整翻译（简体中文 `zh-CN`、繁体中文 `zh-TW`），并无损重打包其余 22 个语言包。

---

## 三、核心技术实现原理（How）

### 1. DIGIC 5 双 Bank 调色板原子锁存（逆向 `ROM1.BIN` 验证）
通过反汇编 EOS M 2.0.2 `ROM1.BIN`（`0xFF129FBC`、`0xFF12A6D4..0xFF12A6E0`、`0xFF12CACC..0xFF12CAD8`），确认 DIGIC 5 的调色板 Bank 选择寄存器 `0xC0F143F8` 与 BMP 显存地址寄存器 `0xC0F140D0/D4` 均由 `0xC0F14078 = 1` 在硬件 VBlank 边沿影子锁存，且必须在更新非活跃 Bank 和 `0xC0F143F8` **之后**再置位 `0xC0F14078 = 1`：

```text
1. 获取 DryOS 信号量 hw_disp_sem（串行化 ui_task 与 gui_main_task）
2. 若上一次调色板锁存仍在途 (hw_pal_latch_pending != 0)，等待 0xC0F14078 bit 0 自清零
   （若仅有刚提交的显存翻页锁存，则不空等，让新显存与新调色板在同一 VBlank 原子生效）
3. 将 255 项调色板写入非活跃 Bank（0xC0F14400 或 0xC0F14800）
4. 写 0xC0F143F8 = new_bank，紧接着写 0xC0F14078 = 1 触发 VBlank 硬件原子切换
5. 当切全黑（k == 0 / palette_black）或恢复佳能调色板（palette_canon）时同步等待锁存完成，
   并镜像写入另一 Bank，保证后续清显存或退出 UI 绝对无错色闪屏
```

### 2. 指针跟踪硬件双缓冲（`filmroll.c`）
- 摒弃易受佳能内部缓冲对调影响的相对槽位 `0/1`，改用绝对指针 `hw_vram_cur` 跟踪硬件当前扫描输出的前台缓冲，并用独立的 `hw_vram_latch_pending` 标记翻页状态。
- 全屏/大区域更新（`y1 - y0 >= 120`）写入离屏后台缓冲并经 `0xC0F140D0/D4` + `0xC0F14078 = 1` 在 VBlank 原子翻转；退出 UI（`film_ui_close()`）严格先 `palette_black()` 锁黑，再执行 `hw_vram_restore()` 切回 `bmp_vram_real()` 并等待锁存完成。

### 3. 未冲洗 CR2 快速预览与无断层管线（`fos_dark.c` + `fos_print.c`）
- **色彩**：使用预计算的 12-bit 线性转 sRGB LUT，结合跳过 CR2 IFD2 行 0 校准条与 4×4 采样中位切分，兼顾画质无断层与解码速度。
- **缓存与预取**：缩略图页利用 `ML/DARKROOM/RAWSHEET.BIN`（345 KB 单文件滚动缓存，带 `RSH1` 魔数/卷号/张数头校验）避免重复解码；大图页维护 12 槽 LRU 帧缓存，并在空闲 tick 中以每步 120 行增量解码相邻 CR2 帧。
- **防跳帧渐变**：针对 30 Hz VBlank 与 60 ms `dt` 上限，在 `PV_OUT` / `PV_IN` 与 `enter_t` / `leave_t` 引入首帧 `dt` 限幅标志（`pv_fade_first` / `enter_first` / `leave_first`），确保读卡或绘制阻塞后仍完整输出 4–6 帧平滑渐变。

### 4. 开机幕布与没电保护（`filmhook.c` + `filmroll.c`）
- `filmhook_task` 在 Stage A 仅通过 `canon_gui_disable_front_buffer()`（纯 RAM 标志位）与双缓冲黑屏填充拦截佳能原生界面，彻底避开开机 0–700 ms 期间 DispDev 初始化敏感窗口；Stage B 等待 `t >= 720 ms` 且 `t - t_disp >= 350 ms` 后再操作硬件调色板。
- 在开机幕布三阶段循环及 `startup_task()` / `low_batt_step()` 均加入 `battery_level_bars == 3 || CURRENT_GUI_MODE == 35` 检测，没电时立即清双缓冲、恢复调色板并调用 `canon_gui_enable_front_buffer(1)` + `redraw()`，绝不遮挡佳能原生换电池提示。

---

## 四、安装与使用说明

1. 确认相机为 **Canon EOS M（一代）** 且已刷好 **官方固件 2.0.2** 并开启 Magic Lantern 启动标志（Bootflag）。
2. 备份现有 SD 卡数据，将发布包中的 `autoexec.bin` 与 `ML/` 目录覆盖复制到 SD 卡根目录（若此前已安装 M-Film 0.3.0 资源包，仅替换根目录 `autoexec.bin` 即可；首次安装请完整复制发布包内容）。
3. macOS 用户复制后建议执行 `dot_clean -m /Volumes/EOS_DIGITAL && sync` 清理隐藏 `._*` 文件再安全弹出。
4. 实机运行日志位于 SD 卡 `ML/FILMROLL.LOG`，可用于核验 VBlank 锁存（`vsync: latch-ok`）、切屏帧率与读卡耗时。

---

## 五、从源码编译

在 macOS / Linux 下使用 **ARM GNU Toolchain (GCC 14)** 与 Magic Lantern 源码树即可复现构建：

```bash
make -C <magiclantern_tree>/platform/EOSM.202 \
     CONFIG_MODULES=n FATAL_WARNINGS=y -j4
```

生成产物位于 `platform/EOSM.202/build/autoexec.bin`。

---

## 六、已知限制与致谢

- **适用范围**：本修改仅在 **Canon EOS M (2.0.2)** 实机验证，不保证兼容其他 EOS 机型或不同固件版本。
- **风险提示**：第三方固件存在一定风险，请务必在电量充足环境下测试，拍摄重要素材前先自行充分验证。
- **致谢**：
  - 感谢原作者 [HNGSeries](https://github.com/HNGSeries/mfilm-canon-film-simulation) 开发出色的 **M-Film** 胶片模拟系统；
  - 感谢 **Magic Lantern** 团队为 Canon EOS 平台提供的底层框架与开源生态。
- **许可协议**：沿用原项目开源协议（详见 `LICENSE.txt` 与 `THIRD_PARTY.txt`）。
