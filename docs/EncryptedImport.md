# 加密音乐导入（0.15.0）

从 Finder「打开方式」、窗口或 Dock 拖入文件，沿用原编辑界面。导入在本机独立的 `ShengkeImport` 子进程中完成，显示进度并可取消；成功后才替换当前音频。程序不连接转换网站，不读取音乐客户端的登录态，也不自动获取外部密钥。

## 当前范围与证据

扩展名只用于选择导入通道；实际算法由文件头、尾部密钥结构和解密后的音频头共同判断。相同扩展名不保证相同加密版本，下面的验证不代表平台全部现行下载格式。

| 格式/内容 | 已实现 | 本轮验证 |
| --- | --- | --- |
| NCM / CTENFDAM | 内置 AES 密钥块及音频数据解密 | 上游完整 4 秒 NCM：44.1 kHz、双声道、内部 FLAC 16-bit；导入和 WAV 回读通过。其他真实 NCM 变种未验证 |
| QMC Static | 固定掩码，按内容识别 | 上游 QMC0 64 KB 明文对照逐字节一致；完整合成 MP3 导入/回读通过；完整真实 QMC0 未验证 |
| QMC Map / RC4 | 内置尾部密钥、长度尾标及 QTag | 上游 MFLAC Map、MGG Map、MFLAC RC4、MFLAC0 RC4 四组各 64 KB 对照一致；完整合成 FLAC 导入通过。QTag 为合成验证；完整真实文件及其他变种未验证 |
| QMC EncV2 密钥包装 | 按固定上游算法解双层 TEA | 已接入，实际样本未验证 |
| MGG 内部 Ogg Vorbis | 单流 Vorbis，校验页面 CRC、序号、结束页与解码帧数 | 完整 3 秒合成 MGG/Vorbis：48 kHz、双声道、144000 帧；播放引擎与原始载荷一致性通过。完整真实 MGG 未验证 |
| KWM 经典头 | 1024 字节头、文件种子掩码 | 合成 MP3 载荷逐字节恢复；真实 KWM 未验证 |
| QMC STag / 需要外部 ekey 的变种 | 拒绝导入，不冒充正常音频 | STag 明确提示缺少密钥；本版没有手动密钥输入功能 |
| KGM / VPR | 识别已知头并提示版本不支持 | 尚未接入解密；不列为支持格式 |
| Moo / TM / JOOX / XM / X2M / X3M / MG3D 等 | 保留探测接口与文件入口 | 后续扩展，尚未实现 |

内部 MP3、FLAC、WAV、AIFF、M4A/AAC 交由 macOS 解码；Vorbis 使用固定版本 stb_vorbis。Ogg Opus、串接/多流 Ogg、超过双声道的音频明确拒绝。解码 PCM 上限为 2 GiB；不是对可打开时长的统一承诺。

## 保存与缓存

- 加密格式仅作为导入来源，原始路径、加密类型、内部编码和临时解密文件分开保存。解密阶段直接恢复原压缩字节，不进行有损转码。
- 「写入并覆盖原文件」禁用；⌘S 和未保存关闭提示都走「保存为副本」。可选现有普通格式，内部编码可写出时优先默认；Vorbis 目前仅可读，默认 WAV 24-bit。
- 「删除源文件并保存为 WAV」先生成并回读校验完整 WAV，再将原加密源文件移入废纸篓；同名 WAV 自动避让，失败不删除原件。
- 普通音频不得写成 NCM/QMC 等加密扩展名；普通音频原来的覆盖保存继续可用。保存 MP3/AAC 时仍会重新编码，标签和封面不会随编辑结果保留。
- 临时数据位于 macOS 临时目录的 `ShengkeImports/import-*`，每次任务单独创建、仅本用户可读写。取消会停止并回收子进程；失败、关闭文件、正常退出和换文件后清理对应缓存。应用崩溃/系统强制结束后的缓存清理尚未实现，不作已完成承诺。

## 来源、许可与验证复现

算法依据 [Unlock Music 可读镜像](https://github.com/Feng11z/unlock-music/tree/57f59543db33fa35efd368e2f86ca33c87b40203)，MIT；TEA 代码同时保留 Go BSD-3-Clause 通知。C++ 有界适配及所参考源文件、哈希位于 [ThirdParty/unlock-music](../ThirdParty/unlock-music/UPSTREAM.json)。[stb_vorbis](../ThirdParty/stb/UPSTREAM.json) 选择上游 MIT 许可。两者随应用附许可证与完整对应源码。

[pushbox/qmc2](https://github.com/pushbox/qmc2/tree/7d3a4cf6b2cca394884fc90afc825e50f3c44bd7) 和 [bordendeng/qmc-decrypt](https://github.com/bordendeng/qmc-decrypt/tree/8b2c93d6129e894d8493e88e7fe11d9a0089710a) 仅作实现及缺少密钥情形的对照，未编入依赖。

真实 NCM 来自 [taurusxin/ncmdump 的 test/test.ncm](https://github.com/taurusxin/ncmdump/blob/main/test/test.ncm)，Git blob 固定为 `6fce6bb104b72b17495a2a0a17eb17cdbd2de623`。QMC 对照来自固定镜像的 `testdata/`。这些音频样本不随本项目源码或应用再分发。

```sh
./scripts/check-import.sh
# 可选：提供自行获取的固定上游 testdata 目录和 NCM 样本
./scripts/check-import.sh /path/to/testdata /path/to/test.ncm
# 使用上一条打印的合成测试目录，只运行关联原生 UI 检查
./scripts/check-cpp-ui.sh import /path/to/import-checks.XXXXXX
```

测试不自动下载音乐。已有 ffmpeg 时仅用它生成合成 Vorbis 测试信号，不将它作为应用运行依赖。没有 ffmpeg 时跳过该可选信号；原生 UI 的 Vorbis 检查需使用包含 `tone.ogg` 的测试目录。
