# MY Dot

**After Effects 原生点阵与半调插件**

让图层变成可控的点阵：从规则网格、图像半调，到随机化、自定义形状及空间效果器。支持 CPU 软件渲染、NVIDIA CUDA 和 AE 多帧渲染。

[![Release](https://img.shields.io/github/v/release/MYdesignTool/MY-Dot?include_prereleases&label=Release)](https://github.com/MYdesignTool/MY-Dot/releases)
[![Platform](https://img.shields.io/badge/Windows-x64-0078D4)](#兼容性)
[![After Effects](https://img.shields.io/badge/After%20Effects-2023%2B-9999FF)](#兼容性)
[![License](https://img.shields.io/badge/License-GPL--3.0-blue)](LICENSE)

**[下载插件](https://github.com/MYdesignTool/MY-Dot/releases)** · [安装与快速上手](#安装) · [开发文档](docs/development.md) · [反馈问题](https://github.com/MYdesignTool/MY-Dot/issues)

> **开发预览版**：当前仍处于预发布阶段。部分交互、跨版本兼容及旧工程迁移仍需验证，建议在工程副本中试用。主分支可能包含尚未打包发布的改进。

## 主要功能

| 功能 | 说明 |
| --- | --- |
| 点阵与布局 | 独立 X/Y 间距、大小、颜色、不透明度、中心位置、单点及全局旋转。 |
| 六种点形 | 圆形、矩形、圆角矩形、十字、星星及自定义形状。自定义引用图层，仅取 Alpha，保留孔洞及半透明边缘。 |
| 图像半调 | 以源图亮度或 Alpha 控制点的大小，支持反转；也可使用固定大小生成规则点阵。 |
| 遮罩与背景 | 支持图层 Alpha、无遮罩与自定义遮罩图层及反转；可在透明背景上输出，或叠加至原图层。 |
| 随机化 | 固定种子，独立调整大小、旋转、不透明度、X/Y 偏移和 HSV。 |
| 空间效果器 | 五种模式，控制点的大小、不透明度、旋转与 HSV；支持合成/图层面板中的可视化控制。 |
| 渲染 | 8/16/32 bpc，CPU 软件渲染、CUDA 加速和 AE 多帧渲染，由同一 AEX 提供。 |

## 兼容性

| 项目 | 要求 |
| --- | --- |
| 操作系统 | Windows x64 |
| After Effects | 目标支持 AE 2023（23.x）及以上版本；公开预发布版的宿主验证范围为 AE 2023 23.5，详见 [验证记录](docs/validation.md) |
| 色深 | 8、16、32 bpc |
| 软件渲染 | 不要求 NVIDIA 显卡 |
| GPU 加速 | NVIDIA CUDA，计算能力 7.5 及以上、兼容驱动；无需额外安装 CUDA Toolkit |
| 其他 GPU 后端 | 暂不支持 OpenCL 或 Metal；可使用软件渲染 |

## 安装

1. 前往 [GitHub Releases](https://github.com/MYdesignTool/MY-Dot/releases)，下载 Windows x64 ZIP 包并解压。
2. 退出 After Effects，将 `MY Dot.aex` 放入对应 AE 版本的 `Support Files\Plug-ins` 目录（或其中的子目录）。
3. 确保同一个 AE 版本只安装一份 MY Dot，重新启动 AE。
4. 选中图层，从 **效果 → MY → MY Dot** 添加效果，也可以在「效果和预设」中搜索 MY Dot。

点击效果标题旁的 **Options（选项）** 查看版本和开发构建号，不会修改参数。插件参数支持简体中文和英文；Windows OEM 代码页为 936 或 UTF-8 时显示中文，其余环境回退为英文。

## 快速上手

### 规则点阵与图像半调

- 在纯色层上添加效果，默认点直径为 10 px，点心间距为 20 px；分别调整 X/Y 间距控制网格密度。
- 固定大小生成规则点阵；将「点大小模式」切换为源图亮度或源图 Alpha，即可按图像信息改变点的直径。启用反转可翻转映射关系。
- 调整中心、全局旋转及单点旋转类型。三种旋转类型分别为默认、指向中心及固定角度。
- 默认遮罩使用当前效果输入图层的 Alpha；选择「无」可在透明区域生成点。

### 自定义形状、随机化与合成

- 选择「自定义形状」并指定图层。插件按其非零 Alpha 包围盒居中、等比缩放，仅使用 Alpha，不使用源 RGB；颜色仍由插件控制。
- 展开「随机化」，设置种子与各通道强度。同一网格坐标与种子确定随机结果。
- 「在透明上」只输出网点，适合将点阵作为独立素材合成；「在原图层上」将点阵直接叠加至输入图像并保留原图透明度。

### 空间效果器

勾选「启用效果器」，先将网点大小影响设为 +100% 以观察空间变化。位置、大小范围、角度及衰减控制影响区域；所有影响通道默认归零。

| 模式 | 行为 |
| --- | --- |
| 径向 | 由中心向外衰减至零。 |
| 径向镜面 | 半径一半处最强，内外两侧衰减。 |
| 线性 | 沿指定方向由强到弱过渡。 |
| 线性镜面 | 中心轴两侧对称衰减。 |
| 使用自定义贴图 | 以指定图层的亮度 × Alpha 作为权重，不替换点颜色；移动效果器中心可平移采样范围。 |

选中效果并打开 AE 图层控件后，可在合成/图层面板拖动中心、范围或方向控制柄。图层面板需选择 MY Dot 视图并启用「渲染」。效果器中心独立于点阵中心；范围参数为直径，0 时不产生影响。贴图模式未选有效图层时不产生影响。

## GPU 与多帧渲染

在 AE 的「文件 → 项目设置 → 视频渲染和效果」选择 Mercury GPU 加速（CUDA），或选择仅软件模式。多帧渲染由 AE 的内存与性能首选项控制。

- 同一个插件包含软件和 CUDA 路径；缺少兼容设备或请求不适合 GPU 时保留软件路径。
- GPU 支持全部点形、半调、随机化、遮罩、背景模式与效果器。
- 实际速度取决于分辨率、点密度、输入图层与合成方式。4K 原图层叠加和超密随机点阵仍可能出现慢帧；短序列与低分辨率也可能由 CPU 更快完成。

更详细的渲染策略、测试方法和性能数据参见 [开发文档](docs/development.md) 与 [验证记录](docs/validation.md)。

## 从源码构建

需要 Visual Studio 的 C++ 桌面开发工具、Windows SDK、CMake 3.21+、Python 3.8+（64 位）、Adobe After Effects SDK 和 NVIDIA NVRTC（构建时使用）。本仓库不附带 Adobe SDK 或 CUDA Toolkit。

在配置好工具链的 PowerShell 中执行：

```powershell
$sdk = 'D:/SDK/AfterEffects/Examples'
$nvrtc = 'C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v11.8/bin/nvrtc64_112_0.dll'
cmake -S . -B build -A x64 "-DAE_SDK_ROOT=$sdk" "-DMYDOT_NVRTC=$nvrtc"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure -V
```

生成文件：`build/Release/MY Dot.aex`。具体依赖、独立核心测试、CUDA 基准、隔离 AE 宿主回归和交互验证方法见 [开发文档](docs/development.md)。

## 问题反馈

请通过 [GitHub Issues](https://github.com/MYdesignTool/MY-Dot/issues) 提交问题，尽量附上 AE 版本、MY Dot 的 Options 版本号、操作系统、CPU/GPU、项目色深与渲染模式，以及可复现步骤或示例截图。

## 开源许可

MY Dot 的项目原创代码采用 **GNU General Public License v3.0（GPL-3.0-only）**，完整条款见 [LICENSE](LICENSE)。Adobe After Effects SDK、NVIDIA CUDA/NVRTC 等外部依赖不由本项目重新授权，适用其各自的许可条款。

© MYdesignTool
