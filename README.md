# MY Dot

Windows x64 的 After Effects 原生点阵与半调效果。支持 8、16、32 bpc 和多帧渲染，可选 NVIDIA CUDA。效果分类为 **MY**，显示名和 matchName 均为 **MY Dot**。目标宿主为 AE 2023 起，实测范围见[验证记录](docs/validation.md)。

## 使用

把自行构建的 `MY Dot.aex` 放入目标 AE 的 `Support Files/Plug-ins` 子目录，确保只保留一份，重启后在「效果 → MY → MY Dot」添加。开发测试可以直接使用下方的隔离测试脚本。不要把 `artifacts` 下的测试目录整体安装到 AE。

「基础设置」默认展开，按顺序包含形状与外观、点阵布局、半调与遮罩、背景与输出。「随机化」和「效果器」默认收起。单点旋转、全局旋转、随机色相、效果器角度、效果器旋转和效果器色相的拨盘，以及随机旋转滑块，初始均收起。可以直接编辑数值，也可按需展开。

- **规则点阵**。在纯色层上应用效果，默认直径 10 px、点心间距 20 px。X、Y 间距独立。网格旋转围绕 G04，单点可以随网格、指向中心或保持固定角度。固定种子和网格坐标决定各随机通道。
- **图像半调**。将 H01 设为源图亮度或源图 Alpha。直径随采样值线性增加，H02 可反转。亮度采用直通 RGB 的 Rec.709 权重。默认遮罩读取所在层 Alpha，选「无」可在透明区域生成点。
- **自定义形状**。S01 选择自定义形状，S03 指定图层。按当前帧的非零 Alpha 包围盒居中、等比缩放。保留孔洞和半透明边缘。未选或无有效 Alpha 时不画点。S04、随机化和效果器共同决定颜色。
- **输出**。透明背景默认开启。关掉后使用 B02 填满间隙。重叠点先在预乘空间合成，再对点阵施加一次遮罩。与 AE 交换直通 ARGB，保留半透明颜色。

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

两种构建都支持 AE 多帧渲染。每帧使用独立参数快照和临时缓冲区。CUDA 构建可在项目设置中启用 Mercury GPU 加速 (CUDA)，也可切到仅软件模式。AE 决定实际调度和并发帧数。短序列、低分辨率和需要频繁转换像素格式的场景中，CPU 多帧渲染可能更快。

CUDA 路径支持圆形、矩形、圆角矩形、十字和星星，以及半调、随机化、遮罩、透明或实色背景和五种效果器。GPU 直接读写 AE 提供的浮点 BGRA 缓冲区。自定义 Alpha 点形、候选点过多的区块或缺少可用 CUDA 设备时，走 CPU 路径。自定义效果贴图 E07 可在 GPU 上采样。当前没有 OpenCL 或 Metal 后端。

## 构建和测试

使用带有 C++ 桌面工具、Windows SDK 和 CMake 的 Visual Studio。SDK 路径指向 Adobe After Effects SDK 的 Examples 目录，内含 Headers、Util 和 Resources/PiPLtool.exe。仓库不附 SDK。以下命令在项目根目录的开发者 PowerShell 中执行。

```powershell
cmake -S . -B build -A x64 -DAE_SDK_ROOT="D:/SDK/AfterEffects/Examples"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure -V
```

插件生成于 `build/Release/MY Dot.aex`。不提供 SDK 时可用新的构建目录和 `-DAE_SDK_ROOT=""` 单独构建核心与几何测试。用独立进程分别运行基准，以便每行使用独立的进程峰值内存。

```powershell
foreach ($case in '1080p-sparse','1080p-dense','4k-sparse','4k-dense') {
    & .\build\Release\mydot_benchmark.exe $case
}
```

### 可选 CUDA 构建

另需 64 位 Python 3.8+、NVIDIA NVRTC 及同目录下匹配的 builtins DLL。示例使用 11.8，按本机安装位置调整路径。构建时生成 compute_75 PTX 并嵌入 AEX，运行时只加载系统 NVIDIA 驱动。显卡需支持计算能力 7.5 或更新版本及相应 PTX。显卡测试直接比较真实设备和 CPU 浮点输出，缺少驱动时会标为跳过。

```powershell
$sdk = 'D:/SDK/AfterEffects/Examples'
$nvrtc = 'C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v11.8/bin/nvrtc64_112_0.dll'
cmake -S . -B build-cuda -A x64 "-DAE_SDK_ROOT=$sdk" -DMYDOT_CUDA=ON "-DMYDOT_NVRTC=$nvrtc"
cmake --build build-cuda --config Release
ctest --test-dir build-cuda -C Release --output-on-failure -V
```

### AE 宿主回归

在允许脚本写入文件的测试环境，使用 PowerShell 7.4 以上、Python 3 和 Pillow 进行宿主验证。先省略 `-Execute` 查看计划。脚本拒绝覆盖已安装的同名插件，只会临时链接本次构建，启动新进程，并在结束时核对哈希、移除链接。证据位于 `artifacts/host/<run-id>/`。

```powershell
$ae = 'D:\Software\Adobe\Adobe After Effects 2023\Support Files'
.\tests\host\run.ps1 -SupportFiles $ae
.\tests\host\run.ps1 -SupportFiles $ae -Execute
```

使用 `python tests/host/compare.py <基线运行目录> <新运行目录>` 比较同一宿主中两个已验证构建的全部基线 PNG。脚本核验运行记录和 AEX 哈希，再逐像素检查 RGBA 并记录最大差值。

已安装 MY Dot 时，可用独立标识 `MY Dot QA` 做对照。以下命令沿用 CUDA 构建中的路径。第一轮在软件引擎下执行，第二轮启用 CUDA，第三轮使用 AE 渲染队列与原生回调日志，要求 `TIFF Sequence with Alpha` 输出模板。省略最后一轮的 `-Cuda` 可单测 CPU 多帧渲染。QA 含跟踪和测试开关，仅用于临时验证。

```powershell
cmake -S . -B build-qa -A x64 "-DAE_SDK_ROOT=$sdk" -DMYDOT_QA=ON -DMYDOT_CUDA=ON "-DMYDOT_NVRTC=$nvrtc"
cmake --build build-qa --config Release --target MyDot
$qa = @{SupportFiles=$ae; Binary='build-qa/Release/DotQA.aex'; QA=$true; Execute=$true}
.\tests\host\run.ps1 @qa
.\tests\host\run.ps1 @qa -Cuda
.\tests\host\run.ps1 @qa -Acceleration -Cuda
```

### 自动检查两个视图

在独立构建目录中启用诊断代码。此构建只用于测试。脚本通过 JSX 切换面板及模式，不需要操作鼠标。它记录 AE 的 DRAW 回调，使用相同坐标转换在参数副本上模拟拖动，核对手柄、引导线和回写值。结果保存在 `panel-results.json`，通过标志为 `panelProbeVerified`。普通构建默认关闭诊断。

```powershell
cmake -S . -B build-trace -A x64 -DAE_SDK_ROOT="D:/SDK/AfterEffects/Examples" -DMYDOT_PANEL_PROBE=ON
cmake --build build-trace --config Release --target MyDot
.\tests\host\run.ps1 -SupportFiles $ae -Binary 'build-trace/Release/MY Dot.aex' -PanelProbe -Execute
```

### 单独复查鼠标交互

执行 `.\tests\host\run.ps1 -SupportFiles $ae -Interactive -Execute -TimeoutSeconds 900` 打开临时工程。向该次目录的 `command.txt` 写一行递增序号和命令，例如 `1 mode 3`、`2 layer`、`3 zoom 0.5`、`4 key`、`5 undo`、`6 quit`。每次先等 `state.tsv` 回读，再发下一条。用面板画面、实际鼠标操作和 `events.tsv` 中的 `observed` 行一起核验。命令写入参数本身不能证明拖拽成功。

## 维护约定

持久参数编号按 S、G、H、M、R、B、E 分别使用 100 至 700 的组基数加原编号。数组位置和持久 ID 独立。保留所有暂缓编号。插件只在视图事件中绘制辅助线，渲染入口不读取面板状态。

CPU 渲染按 128 × 64 像素分块，限制为单视图 1.28 亿像素、累计 3200 万次候选网格遍历和 5.12 亿次裁切后包围盒像素访问。极小间距、极大尺寸或随机偏移超限时会提示调小复杂度。CUDA 的每个 16 × 8 像素块最多缓存 128 个候选点，按与 CPU 相同的网格顺序进行合成。
