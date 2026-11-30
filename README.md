# 声刻 · Shengke

Native macOS audio editor with a C++17 editing and file I/O core, plus an Objective-C++ bridge to AppKit and AVFoundation. **Version 0.9.0 — C++ development preview.**

声刻是一款 Mac 单文件音频编辑器。编辑、文件读写、调性识别与转调使用 C++17，原生窗口、菜单、拖放和播放录音通过 Objective-C++ 连接 macOS；新应用不编译 Swift。直接从 Finder 打开音频，完成剪辑和试听后保存；不使用工程文件。

`main` 为唯一现行实现，应用名为「声刻 C++」。Swift 源码、测试和构建入口已退役；历史版本可通过 Git 历史查阅。

## 使用方式

在 Finder 右键音频 →「打开方式」→「声刻 C++」，或将文件拖入窗口 / Dock 图标。顶部保留三个文件动作：

1. **写入并覆盖原文件**（⌘S）：按源文件编码保存完整编辑结果。
2. **保存为副本**（⇧⌘S）：在保存窗口选择格式，默认与源文件相同；支持 WAV 16/24/32-bit float、AIFF 24-bit、FLAC、ALAC、AAC 和 MP3。保留采样率/声道，源文件不变。
3. **删除源文件并保存为 WAV**：原目录写入完整 WAV 24-bit，回读验证通过后将源文件移入废纸篓。

三个按钮始终保存完整文件。需要独立片段时，选中后按住选区内部拖到 Finder 文件夹，输出 WAV **48 kHz / 24-bit / 立体声**，首尾各加 **15 ms** 淡入淡出；短片段自动缩短淡化长度。

## 调性识别与转调

**工具 → 识别调性（Key）…** 主动启动 QM Key Detector 分析，在波形上方显示调性区间、变化边界和简谱调号。参数浮窗不会阻挡选择或试听；默认分析窗口 8 秒、最短区间 4 秒。改值后点击「应用」才重新识别，显示进度，已确认区间保留。关闭浮窗保留本次音频的参数与结果。

单击区间选择音频，双击打开修正浮窗；可试听、指定 Key、输入起止秒数或拖动边界。橙色 `?` 表示不确定，绿色 `✓` 表示人工确认。大小调分别显示，例如 **C major · 1=C**、**A minor · 1=C · 6=A**。识别采用 QM 的开源 `GetKeyMode` 核心；合成测试不能代表真实歌曲准确率，结果需要试听核对。

**工具 → 执行转调…** 使用 [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch)。独立选择当前选区或整曲，并提供三种方式：

- 直接输入 −24 至 +24 半音，支持小数。
- 指定参考原 Key 与目标 Key，显示统一升降半音数；保留曲中转调关系。
- 「各段统一到同一目标 Key」：仅对已人工确认、完整覆盖处理范围的区间，分别计算半音数。

普通转调保留大小调性质；不同调式不会被当作普通升降调强行转换。可试听前 5 秒，再点击「执行转调」；一次应用可一次撤销。速度、总帧数、采样率、声道不变，选区外样本保持不变；内部边界自动做 15 ms 平滑过渡。最终保存仍用顶部三个按钮。

## 分路处理

**工具 → 分路处理…**：有选区处理选区，无选区处理整段。A 路保留原声，B 路先提供压缩；效果下拉框预留后续扩展。

- 大旋钮控制线性混合：0% 原声、50% 两路各半、100% 处理声。滚轮每格 1%，Shift＋滚轮 0.1%，也可上下拖动或直接输入百分比。
- 分别试听 A、B 和混合结果；播放中切换或调参数采用 20 ms 平滑，不重新开始播放。输出音量独立于 B 路补偿增益，压缩量和输出峰值随试听更新。
- 双声道联动压缩：阈值、比例、启动、释放、软拐点、B 路补偿增益。固定 3 ms 前瞻已补偿，两路逐帧对齐；选区内部两端做最长 15 ms 过渡，选区外不变。
- 点击「应用」才生效，可一次撤销；试听和取消不改音频。保存仍用三个现有按钮。完整参数已有版本化 C++ 编解码接口；**保存成一键工作流的界面尚未启用**。

[分路实现与验证细节](docs/ParallelProcessing.md)。当前压缩为峰值前馈设计；不模拟特定硬件，不自动做响度匹配或限制输出峰值。

## 插件菜单

菜单栏 **插件** 列出本机 AU、VST3、VST2，支持刷新，查看插件名称、版本及位置。AU 来自系统注册列表，VST 来自系统和当前用户的标准插件目录。当前提供已安装插件清单，**尚未实现插件宿主和音频处理**；扫描不加载 VST 二进制或实例化 AU。VST shell 内部子插件、自定义目录和未注册 AU 不保证逐项显示。

## 编辑与交互

- 菜单栏新增 **工作流 → 管理工作流…**，打开独立的工作流列表窗口；目前为空，具体的一键工作流将逐项加入。
- 波形总览、样本级显示、时间/样本精确选区、剪切、复制、粘贴、删除、裁剪、撤销与重做。
- 删除/剪切中间片段后自动用保留音频交叉叠化，最长 15 ms；重叠使结果额外缩短相应长度。删除开头后，新开头自动加 15 ms 淡入。短片段自适应，整次操作可一次撤销。
- **滚轮以指针下的时间点为中心横向缩放**；Shift＋滚轮或横向滚动平移。
- 选区中上方的小旋钮用滚轮调音量，点击别处完成；边界以约 15 ms 平滑衔接，整次调节可一次撤销。
- 空格播放/停止；P 或逗号暂停/继续；Shift＋空格从光标到末尾。
- 淡入淡出、峰值归一化及预听、静音、倒放、反相和本次编辑内的临时标记。
- 双击标题栏最大化/还原；左右声道峰值、监听音量。
- 右上角「！」记录使用建议，自动保存到 `~/Library/Application Support/WaveStudio/使用建议.md`。升级只更新版本号，保留旧建议；拖入 Markdown 可追加正文。该文件不随源码发布，也不会自动上传。

[详细使用说明](docs/使用说明.md) · [验证范围与已知限制](docs/VERIFICATION.md) · [参与开发](CONTRIBUTING.md)

## 构建 C++ 版

需要 macOS、Xcode 或 Apple Command Line Tools、Python 3。使用系统 Clang 和 Apple SDK，无需 CMake、Qt 或 Swift。部署目标 macOS 14；本机验证为 Apple Silicon / macOS 27.2.1。

```sh
git clone https://github.com/490003183-glitch/shengke.git
cd shengke
./scripts/build-cpp.sh
./scripts/check-cpp.sh
```

构建输出 `dist/声刻 C++.app`，本机 ad-hoc 签名，未经过 Apple 公证。LAME 3.100 原始源码、许可和补丁随仓库提供，首次自动校验并构建；动态库随应用打包。

```sh
# 需本机图形会话和可用音频输出；监听静音，使用合成信号和隔离建议文件。
./scripts/check-cpp-ui.sh
# 可选：直接显示可试听的合成示例。
'dist/声刻 C++.app/Contents/MacOS/ShengkeCPP' --demo
```

CI 构建 C++ 应用、运行核心检查及签名验证，不执行设备或图形会话测试。Signalsmith 和 QM 的固定版本源码及许可随仓库提供，构建不下载这些依赖。应用内附 `Contents/Resources/CorrespondingSource.zip`，包含完整公开源集、依赖和构建脚本。

## 当前限制

- 单/双声道联动编辑；粘贴要求采样率和声道相同。内部处理为 Float32。
- MP3/AAC 保存会重新编码；VBR 按原平均码率处理，不重现原编码器全部参数。
- **尚不保留原标签、封面、BWF 信息或文件内标记。** 源编码保存不等于元数据保真。
- 选区、缩放、撤销、调性参数/区间和临时标记只在本次编辑有效；不写入音频标签，无崩溃恢复。
- QM 可能把和弦变化误识别成转调；短片段、相对大小调、静音、非标准调律需要人工核对，尚未完成真实歌曲准确率评测。
- 跨窗口拖放的 Finder 落盘尚未完成 GUI 验收，输出格式/淡化已通过 C++ 自动检查。
- 真实设备录音、主观音质和无缝循环未验收；多文档、独立声道编辑、跨格式粘贴、设备选择、EQ、独立变速和 AU/VST 插件宿主尚未完成。
- C++ 预览将解码样本保存在内存，共享片段用于撤销；长文件内存尚未专项测量，不沿用 Swift 版的性能结论。

## 源码结构

| 路径 | 内容 |
| --- | --- |
| `Cpp/Core.*` | C++ 片段编辑、撤销、峰值、淡化、缩放、建议存储 |
| `Cpp/AudioFile.*` | C++ AudioToolbox/LAME 编解码、保存回读和重采样 |
| `Cpp/App.mm`、`Cpp/Presentation.inc` | Objective-C++ 原生界面、图标与图表、播放录音连接层 |
| `Cpp/Checks.cpp`、`Cpp/UIChecks.inc` | 合成信号核心检查和本应用原生控件/播放器检查 |
| `Cpp/PitchShift.*`、`Cpp/TransposePanel.inc` | Signalsmith 转调适配及原生工具窗口 |
| `Cpp/ParallelProcessing.*`、`Cpp/ParallelPanel.inc` | 分路压缩、实时平滑试听、大旋钮及参数接口 |
| `Cpp/KeyAnalysis.*`、`Cpp/KeyTools.inc` | QM 离线识别、区间确认与参数浮窗 |
| `Cpp/Plugins.inc` | AU/VST 安装清单与菜单 |
| `ThirdParty/qm-dsp/` | QM Key Detector 所需 DSP 核心及 KissFFT、许可与校验清单 |
| `Resources/` | 应用配置与独立绘制的图标 |
| `ThirdParty/signalsmith/` | 固定版本 Stretch / Linear 头文件、许可证和校验清单 |
| `ThirdParty/lame/` | 上游源代码压缩包、许可、补丁及依赖说明 |
| `scripts/` | 构建脚本与图标生成器 |

本地开发台账、参考软件说明书/网页快照、测试音频、构建缓存、机器路径日志和个人使用建议均不包含在公开仓库中。

## 许可

集成 GPL QM 核心后的完整应用按 **[GPL-2.0-or-later](LICENSE)** 发布。项目原创部分保留 [MIT 许可](LICENSE-MIT)，Signalsmith 保留 MIT，LAME 保留 GNU Library GPL v2-or-later，KissFFT 保留 BSD；各自声明不被覆盖。构建包随附完整对应源码与构建脚本，详见 [NOTICE](NOTICE.md) 和 [QM 接入说明](ThirdParty/qm-dsp/INTEGRATION.md)。

本项目独立实现，不隶属于 Felt Tip，也未获其背书。参考软件的手册、截图、图标和源代码不随仓库发布。
