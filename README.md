# MY Dot

Windows x64 的 After Effects 原生点阵与半调效果。支持 8、16、32 bpc、多帧渲染和 NVIDIA CUDA。效果分类为 **MY**，显示名和 matchName 均为 **MY Dot**。目标宿主为 AE 2023 起，实测范围见[验证记录](docs/validation.md)。

## 使用

把自行构建的 `MY Dot.aex` 放入目标 AE 的 `Support Files/Plug-ins` 子目录，确保只保留一份，重启后在「效果 → MY → MY Dot」添加。开发测试可以直接使用下方的隔离测试脚本。不要把 `artifacts` 下的测试目录整体安装到 AE。

形状与外观、点阵布局、半调与遮罩、背景直接显示在效果根目录。「随机化」和「效果器」默认收起。随机化中的「旋转」以度为单位。单点旋转、全局旋转、随机色相、效果器角度、效果器旋转和效果器色相的拨盘，以及随机旋转滑块，初始均收起。可以直接编辑数值，也可按需展开。

点击效果标题旁的「选项」（Options）可查看版本和开发构建号。此操作不改变参数。

- **规则点阵**。在纯色层上应用效果，默认直径 10 px、点心间距 20 px。X、Y 间距独立。网格旋转围绕 G04，单点可以随网格、指向中心或保持固定角度。固定种子和网格坐标决定各随机通道。
- **图像半调**。将 H01 设为源图亮度或源图 Alpha。直径随采样值线性增加，H02 可反转。亮度采用直通 RGB 的 Rec.709 权重。默认遮罩读取所在层 Alpha，选「无」可在透明区域生成点。
- **自定义形状**。S01 选择自定义形状，S03 指定图层。按当前帧的非零 Alpha 包围盒居中、等比缩放。保留孔洞和半透明边缘。未选或无有效 Alpha 时不画点。S04、随机化和效果器共同决定颜色。
- **背景**。B01 只有「在透明上」和「在原图层上」。默认选前者，只输出点阵。后者将点阵叠加在当前效果的输入图像上，保留原图透明度和浮点高光。重叠点先在预乘空间合成，遮罩只作用于点阵，不重复遮罩原图。8 bpc 按 AE 的字节合成规则将透明点阵叠加到原图。16 和 32 bpc 继续使用浮点中间值。

## 视图内效果器

选中效果并打开 AE 的图层控件，勾选 E01。在合成或图层面板中拖动黄色中心，改变 E02。点阵中心 G04 不跟随。图层面板的「视图」选择 MY Dot 并勾选「渲染」。所有影响通道初始为零，先把「网点大小」设为 +100% 即可看到空间变化。

| 方式 | 交互与取样 |
| --- | --- |
| 径向 | 青色半径柄改变 E03 直径。中心最强，外圈衰减到零。 |
| 径向镜面 | 外圈表示作用边界，内环标出半径一半处的峰值。 |
| 线性 | 两端限定从强到弱的过渡区，拖动端点改变直径，橙色方向柄改变 E04。 |
| 线性镜面 | 中心轴两侧对称衰减。可以拖动轴本身平移中心。 |
| 自定义贴图 | E07 图层亮度乘 Alpha 决定权重。中心初始位置保持贴图原位，移动 E02 让采样框和贴图同步平移，保持原尺寸。无贴图时权重为零。 |

E03 为零时所有方式均不生效。E05 的 0% 是硬边，100% 使用完整的平滑过渡。每个网点在其实际点心计算一次权重，依次调整现有尺寸、不透明度、单点旋转及 HSV。贴图不参与填色。E08 与 M03 分别沿用相应图层选择器的 AE 原生来源菜单。独立朝向和 LookAt 暂未实现。

## 渲染方式

同一个 `MY Dot.aex` 支持 Mercury GPU 加速 (CUDA)、仅软件模式和 AE 多帧渲染。每帧独立使用参数、图层和临时缓冲区。AE 负责选择渲染路径及并发帧数。短序列、低分辨率和需要频繁转换像素格式的场景中，CPU 多帧渲染可能更快。

CUDA 路径支持全部六种点形、半调、随机化、遮罩、两种背景和五种效果器。自定义点形在显卡上查找有效 Alpha 边界、生成多级采样图并按尺寸过滤。变更贴图或切换到全透明帧时，会按当前帧重新计算。网格角度为零、间距能形成短周期且各点样式相同时，可以复用一个完整周期的图案。遮罩和原图始终按输出像素取样。带随机化或效果器的点阵可复用当前帧的点心、颜色和形状信息。超密点阵按固定顺序分批绘制，长任务分段检查取消请求。当请求区域按 BGRA 浮点格式计算达到 64 MiB、且 AE 确认输入完全覆盖该区域并完全不透明时，默认遮罩可以省去像素传输。小请求沿用常规取图，以保留 AE 的多帧调度。半调、反转遮罩和「在原图层上」仍会读取所需图层。

选择「在原图层上」时，插件可在 AE 提供的 8 bpc 图像上直接用 CPU 分行并行合成，减少整帧浮点格式转换。该优化仅用于按 GPU 浮点格式计算达到 64 MiB 且输入完整覆盖的请求。要求网格不旋转、点样式固定、直径不超过较小间距的 4 倍，且使用默认正向遮罩或无遮罩。全、半、四分之一或八分之一分辨率下，两个间距折算到预览画面后都须为 1 到 128 的整数像素。合成时逐像素读取原图的 Alpha 和 RGB。当 AE 未确认输入完全不透明时，插件还会检查前置图层在相邻时间的状态。输入变化时优先让 CUDA 继续处理，保留软件回退。自定义点形、半调、随机点阵和 16/32 bpc 继续支持 CUDA。

对静态渐变等取图较慢的输入，插件会通过 AE 的计算缓存复用完整的 8 bpc 底图。缓存只用于全分辨率整帧且单份底图不超过 64 MiB 的请求。每帧重新查询 AE 的输入状态，并把当前时间段、整个上游图层的状态及渲染设置一起用于校验。改变渐变颜色或上游动画后会按新状态取图。同一输入的并发帧可共享第一次取图。首次取图、缓存淘汰或未命中仍有开销。

超密随机星形在满足尺寸和相邻网格数量上限时，先保守筛掉不可能覆盖像素的网点，再以双精度计算形状并按原顺序叠加。输出分块边长从 256 像素按需缩至 128 或 64 像素，每帧网格缓存最多 16 MiB。申请失败时仍可使用分批 CUDA 绘制。

缺少可用 CUDA 设备、主机选择软件模式或请求超出安全上限时，插件仍有内置软件渲染路径。极端参数组合可能触发复杂度限制。当前没有 OpenCL 或 Metal 后端。

## 构建和测试

使用带有 C++ 桌面工具、Windows SDK 和 CMake 的 Visual Studio、64 位 Python 3.8+、NVIDIA NVRTC 及同目录下匹配的 builtins DLL。SDK 路径指向 Adobe After Effects SDK 的 Examples 目录，内含 Headers、Util 和 Resources/PiPLtool.exe。仓库不附 SDK。以下命令在项目根目录的开发者 PowerShell 中执行。NVRTC 示例使用 11.8，已设置 `CUDA_PATH` 且 bin 目录下有对应 DLL 时可省略 `MYDOT_NVRTC` 参数。

```powershell
$sdk = 'D:/SDK/AfterEffects/Examples'
$nvrtc = 'C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v11.8/bin/nvrtc64_112_0.dll'
cmake -S . -B build -A x64 "-DAE_SDK_ROOT=$sdk" "-DMYDOT_NVRTC=$nvrtc"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure -V
```

插件生成于 `build/Release/MY Dot.aex`。构建时嵌入 compute_75 PTX。NVRTC 支持时还会预编译 sm_75、sm_80 和 sm_89 原生代码，以减少驱动首次即时编译的等待。驱动无法加载对应的预编译代码时，插件仍可使用 PTX。用户无需安装 CUDA 工具包。GPU 加速需要计算能力 7.5 或更新的 NVIDIA 显卡和支持该 PTX 的驱动。显卡测试直接比较设备和 CPU 浮点输出，缺少驱动时会标为跳过。没有 AE SDK 时，可在新的构建目录中用 `-DAE_SDK_ROOT=""` 单独编译核心与几何测试。

以下命令分别运行设备与软件基准。设备基准报告首帧和后续 11 次渲染的中位数，含当前帧贴图及网格准备、内核执行和流同步，不含主机图像传输、编码与写盘。软件基准每个场景独立启动进程，便于统计峰值内存。

```powershell
.\build\Release\mydot_cuda_tests.exe --bench
.\build\Release\mydot_cuda_tests.exe --cold
.\build\Release\mydot_cuda_tests.exe --cold-ptx
ctest --test-dir build -C Release -R cuda_pixels --repeat until-fail:10 --output-on-failure
foreach ($case in '1080p-sparse','1080p-dense','4k-sparse','4k-dense') {
    & .\build\Release\mydot_benchmark.exe $case
}
```

`--cold` 和 `--cold-ptx` 分别测试自动选择与强制 PTX 的首次模块初始化。每次命令只在该测试进程中关闭 CUDA 编译缓存，保留磁盘缓存及系统设置。计时从创建好 CUDA 上下文后开始，包含装载模块和查找内核。CTest 的 `cuda_pixels` 与 `cuda_portable` 分别执行两种路径的像素对照。

### AE 宿主回归

在允许脚本写入文件的测试环境，使用 PowerShell 7.4 以上、Python 3 和 Pillow 进行宿主验证。先省略 `-Execute` 查看计划。脚本拒绝覆盖已安装的同名插件，只会临时链接本次构建，启动新进程，并在结束时核对哈希、移除链接。证据位于 `artifacts/host/<run-id>/`。

```powershell
$ae = 'D:\Software\Adobe\Adobe After Effects 2023\Support Files'
.\tests\host\run.ps1 -SupportFiles $ae
.\tests\host\run.ps1 -SupportFiles $ae -Execute
```

若目标目录中恰好有一个正式安装文件，且其 SHA-256 与本次构建相同，可加 `-Installed` 验证该文件。脚本只读取安装目录，无需临时链接。仅适用于正式标识的基础回归。

使用 `python tests/host/compare.py <基线运行目录> <新运行目录>` 比较同一宿主中两个已验证构建的全部基线 PNG。脚本核验运行记录和 AEX 哈希，再逐像素检查 RGBA 并记录最大差值。

已安装 MY Dot 时，可用独立标识 `MY Dot QA` 做对照。以下命令沿用上述 SDK 和 NVRTC 路径。第一轮在软件引擎下执行，第二轮启用 CUDA，第三轮使用 AE 渲染队列与原生回调日志，要求 `TIFF Sequence with Alpha` 输出模板。队列对照保留原有 24 帧，在末尾追加 12 帧密集点阵，两段分别检查回调覆盖和并发。省略第三轮的 `-Cuda` 可单测 CPU 多帧渲染。第四轮在六个场景中各输出 8 帧，记录首帧和其余 7 帧的原生渲染回调耗时中位数。QA 含跟踪和测试开关，仅用于临时验证。

```powershell
cmake -S . -B build-qa -A x64 "-DAE_SDK_ROOT=$sdk" -DMYDOT_QA=ON "-DMYDOT_NVRTC=$nvrtc"
cmake --build build-qa --config Release --target MyDot
$qa = @{SupportFiles=$ae; Binary='build-qa/Release/DotQA.aex'; QA=$true; Execute=$true}
.\tests\host\run.ps1 @qa
.\tests\host\run.ps1 @qa -Cuda
.\tests\host\run.ps1 @qa -Acceleration -Cuda -TimeoutSeconds 360
.\tests\host\run.ps1 @qa -Performance -Cuda
.\tests\host\run.ps1 @qa -Composite
.\tests\host\run.ps1 @qa -Composite -Cuda
.\tests\host\run.ps1 @qa -Profile4K -Cuda -TimeoutSeconds 360
.\tests\host\run.ps1 @qa -Throughput -Cuda -TimeoutSeconds 360
.\tests\host\run.ps1 @qa -ThroughputQueue -Cuda -TimeoutSeconds 360
.\tests\host\run.ps1 @qa -Latency -Cuda -TimeoutSeconds 300
.\tests\host\run.ps1 @qa -IdleStars -Cuda -TimeoutSeconds 300
```

`-Composite` 用 8 bpc 原生双层叠加对照透明点阵，覆盖全部前景和背景 Alpha 组合、额外的彩色输入及三组点阵。检查解码出的 RGBA，也用 AE 的「转换通道」效果检查直通 RGB。`python tests/host/alpha8_reference.py <运行目录>` 可从第一组原生红蓝渐变重新生成 `src/alpha8_rounding.h`，用于核查当前 AE 版本的字节取整行为。

`-Profile4K` 在透明背景默认遮罩、无遮罩、叠加原图三个场景中各输出 32 帧。一帧预热后统计中位数、P95、最慢帧和超过 16.67 ms 的帧数。分段日志区分输入、输出、临时缓冲分配、设备队列已有工作、点阵绘制与释放。用于诊断的额外同步只在 QA 的这项测试中启用。

分段诊断会强制使用可用的 CUDA 路径。要测量插件在 CUDA 项目中的正常路径选择，请运行 `-Throughput -Cuda`。它在 4K 纯色、渐变、变化 Alpha 三种原图上，以及透明和原图两种超密随机星形场景中各输出 32 帧。验证器逐帧核对回调，并将四组原图叠加与透明点阵交给 AE 原生叠加的结果比对。每个通道都必须完全一致。`metrics.json` 中的 `ms` 是插件回调耗时，`export_ms` 还包含 AE 处理与 PNG 输出，两者均以毫秒计。

`-ThroughputQueue -Cuda` 用同一组场景测试多帧渲染，需要 `TIFF Sequence with Alpha` 模板。每组 4K 渲染 12 帧，两组星形各渲染 48 帧。脚本要求每帧有且只有一次对应的渲染回调，每组均有并发帧，且动画帧互不相同。`metrics.json` 记录含写盘的整段耗时 `wall_ms`、最大并发回调数 `peak_overlap` 和每帧 TIFF 四通道像素的 SHA-256 `pixel_hashes`。比较不同构建时，按场景对照哈希列表。原生叠色对照另由 `-Throughput` 执行。

`-Latency -Cuda` 在独立进程中首先渲染透明底的超密随机星形，分别测默认遮罩和无遮罩各 48 帧，比较所有 RGBA 通道。接着验证 4K 静态渐变 16 帧、动画渐变 8 帧和同层改色 8 帧，与 AE 原生双层合成逐像素对照。`metrics.json` 区分首次添加效果、设备初始化、首帧、后续回调和 PNG 导出时间。设备初始化可能发生在首帧出图过程中，不能将各阶段直接相加。

`-IdleStars -Cuda` 每两帧前交替停顿 3 秒和 1 秒，模拟间断预览。每次输出 32 帧透明底超密随机星形。停顿在计时区间之外，记录于 `pause_ms`。脚本逐帧确认实际 CUDA 回调，并保留各帧导出时间。

### 自动检查两个视图

在独立构建目录中启用诊断代码。此构建只用于测试。脚本通过 JSX 切换面板及模式，不需要操作鼠标。它记录 AE 的 DRAW 回调，使用相同坐标转换在参数副本上模拟拖动，核对手柄、引导线和回写值。结果保存在 `panel-results.json`，通过标志为 `panelProbeVerified`。普通构建默认关闭诊断。

```powershell
cmake -S . -B build-trace -A x64 "-DAE_SDK_ROOT=$sdk" "-DMYDOT_NVRTC=$nvrtc" -DMYDOT_PANEL_PROBE=ON
cmake --build build-trace --config Release --target MyDot
.\tests\host\run.ps1 -SupportFiles $ae -Binary 'build-trace/Release/MY Dot.aex' -PanelProbe -Execute
```

### 单独复查鼠标交互

执行 `.\tests\host\run.ps1 -SupportFiles $ae -Interactive -Execute -TimeoutSeconds 900` 打开临时工程。向该次目录的 `command.txt` 写一行递增序号和命令，例如 `1 mode 3`、`2 layer`、`3 zoom 0.5`、`4 key`、`5 undo`、`6 quit`。每次先等 `state.tsv` 回读，再发下一条。用面板画面、实际鼠标操作和 `events.tsv` 中的 `observed` 行一起核验。命令写入参数本身不能证明拖拽成功。

## 维护约定

持久参数编号按 S、G、H、M、R、B、E 分别使用 100 至 700 的组基数加原编号。数组位置和持久 ID 独立。B01 现在是菜单，原背景颜色 B02 已移除。开发期未验证旧工程迁移。插件只在视图事件中绘制辅助线，渲染入口不读取面板状态。

CPU 渲染按 128 × 64 像素分块，限制为单视图 1.28 亿像素、累计 3200 万次候选网格遍历和 5.12 亿次裁切后包围盒像素访问。极小间距、极大尺寸或随机偏移超限时会提示调小复杂度。

CUDA 将自定义点形的第一级缩略图限制在 1024 × 1024 内，连同其余级别和描述信息每帧最多约 5.4 MiB。可选的点阵缓存每帧上限为 16 MiB，无法分配时沿用分块 GPU 路径。普通分块按 16 × 8 或 8 × 4 像素处理，候选点按行分批合成。单视图超过 1.28 亿像素、单个计算区域估计超过 262144 个候选点或网格索引过大时，不向 AE 申报 CUDA 支持。
