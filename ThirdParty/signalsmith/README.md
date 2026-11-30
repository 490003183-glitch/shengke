# Signalsmith Stretch / Linear

声刻的保时长转调使用 Signalsmith Stretch，采用 120 ms 分析窗、15 ms 步长（默认窗、双倍重叠）和 Apple Accelerate FFT。头文件来自官方仓库，未修改；构建不联网下载依赖。

- Stretch 1.3.2： https://github.com/Signalsmith-Audio/signalsmith-stretch ，提交 `88061fd4eda56a2353c5d65c74aa3f4ccf76f9da`。
- Linear 0.6.6： https://github.com/Signalsmith-Audio/linear ，提交 `7bb1c8f36794d6980080ce817c91f8da8fe56a66`；版本与上述 Stretch 的 CMakeLists.txt 一致。
- 两者均为 MIT；分别保留 `LICENSE-Stretch.txt`、`signalsmith-linear/LICENSE.txt`，应用也携带这两份许可。
- `UPSTREAM.json` 记录版本、提交与逐文件 SHA-256。保留完整 Linear 根头文件及平台适配头，方便复核和后续构建。
- 适配代码为 `Cpp/PitchShift.cpp`：等长分块处理，补偿输入/输出延迟，保留声道与标记，内部选区边界 15 ms 过渡；不改变采样率或播放速度。
