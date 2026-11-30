# 声刻 · Shengke

Native macOS audio editor with a C++17 editing and file I/O core, plus an Objective-C++ bridge to AppKit and AVFoundation. **Version 0.6.1 — C++ development preview.**

声刻是一款 Mac 单文件音频编辑器。本分支将编辑与文件读写迁移到 C++17，原生窗口、菜单、拖放和播放录音通过 Objective-C++ 连接 macOS；新应用不编译 Swift。直接从 Finder 打开音频，完成剪辑和试听后保存；不使用工程文件。

此预览位于 `cpp-migration` 分支，应用名为「声刻 C++」。原 Swift 版 0.5.1 的源码和构建入口保留，便于对照。

## 使用方式

在 Finder 右键音频 →「打开方式」→「声刻 C++」，或将文件拖入窗口 / Dock 图标。顶部保留三个文件动作：

1. **写入并覆盖原文件**（⌘S）：按源文件编码保存完整编辑结果。
2. **保存为副本**（⇧⌘S）：在保存窗口选择格式，默认与源文件相同；支持 WAV 16/24/32-bit float、AIFF 24-bit、FLAC、ALAC、AAC 和 MP3。保留采样率/声道，源文件不变。
3. **删除源文件并保存为 WAV**：原目录写入完整 WAV 24-bit，回读验证通过后将源文件移入废纸篓。

三个按钮始终保存完整文件。需要独立片段时，选中后按住选区内部拖到 Finder 文件夹，输出 WAV **48 kHz / 24-bit / 立体声**，首尾各加 **15 ms** 淡入淡出；短片段自动缩短淡化长度。

## 0.6.1 界面恢复

对照原 Swift 版恢复图标工具栏及分组、波形 dB 刻度/样本点/播放头、24 格声道电平表、峰值与削波灯、监听静音、右侧「选区与处理 / 标记」分页、精确时间与样本输入，以及内嵌使用建议。恢复 E 键及菜单中的上一视图操作。界面仍由 Objective-C++ / AppKit 实现，新目标不编译 Swift。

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
git clone --branch cpp-migration https://github.com/490003183-glitch/shengke.git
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

CI 构建 C++ 应用、运行核心检查及签名验证，不执行设备或图形会话测试。原 Swift 版仍可用 `./scripts/build-app.sh` 构建，其历史检查见验证记录。

## 当前限制

- 单/双声道联动编辑；粘贴要求采样率和声道相同。内部处理为 Float32。
- MP3/AAC 保存会重新编码；VBR 按原平均码率处理，不重现原编码器全部参数。
- **尚不保留原标签、封面、BWF 信息或文件内标记。** 源编码保存不等于元数据保真。
- 选区、缩放、撤销和临时标记只在本次编辑有效；无崩溃恢复。
- 跨窗口拖放的 Finder 落盘尚未完成 GUI 验收，输出格式/淡化已通过 C++ 自动检查。
- 真实设备录音、主观音质和无缝循环未验收；多文档、独立声道编辑、跨格式粘贴、设备选择、EQ、压缩、变调变速、AU 插件尚未完成。
- C++ 预览将解码样本保存在内存，共享片段用于撤销；长文件内存尚未专项测量，不沿用 Swift 版的性能结论。

## 源码结构

| 路径 | 内容 |
| --- | --- |
| `Cpp/Core.*` | C++ 片段编辑、撤销、峰值、淡化、缩放、建议存储 |
| `Cpp/AudioFile.*` | C++ AudioToolbox/LAME 编解码、保存回读和重采样 |
| `Cpp/App.mm`、`Cpp/Presentation.inc` | Objective-C++ 原生界面、图标与图表、播放录音连接层 |
| `Cpp/Checks.cpp`、`Cpp/UIChecks.inc` | 合成信号核心检查和本应用原生控件/播放器检查 |
| `Sources/`、`Tests/` | 保留的 Swift 0.5.1 实现与检查 |
| `Resources/` | 应用配置与独立绘制的图标 |
| `ThirdParty/lame/` | 上游源代码压缩包、许可、补丁及依赖说明 |
| `scripts/` | 构建脚本与图标生成器 |

本地开发台账、参考软件说明书/网页快照、测试音频、构建缓存、机器路径日志和个人使用建议均不包含在公开仓库中。

## 许可

项目原创代码和资源使用 [MIT License](LICENSE)。LAME 保留其 GNU Library General Public License v2 或更高版本；完整许可、对应源代码与补丁随附，见 [NOTICE](NOTICE.md) 和 [依赖说明](ThirdParty/lame/README.md)。

本项目独立实现，不隶属于 Felt Tip，也未获其背书。参考软件的手册、截图、图标和源代码不随仓库发布。
