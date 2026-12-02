# 三轨分路处理（0.27.0）

原双路压缩器与大旋钮面板已退役，不再编译。C++17的BranchGraph定义三轨、串联插入和自动化；Objective-C++的BranchWorkspace提供原生轨道头和曲线。A、B、C 初始读取同一份源音频。各轨可独立挂载并写入效果器，按推子、补偿线和 Solo/Mute 混合后，依次送入 Master 插件。默认A为0 dB，B/C为0 dB且Mute；不自动归一化或插入限制器。

## 主窗口模式

分路直接替换主窗口中部编辑区域，保留文件名、三个保存动作、使用建议和底部电平、监听、播放控制，不另开sheet或浮窗。小窗口滚动轨道，参数和应用/取消保持可见，切入时显示A轨。空格播放/停止，逗号暂停/继续，回到开头指当前处理范围起点。分路预听当前为单次，录音和循环在此模式禁用。

应用并返回直接切到主波形，显示读取插件设置、混音进度和生成波形的阶段。完成后显示实际混音，可一次撤销；取消并返回终止后台任务，不改音频。直接保存会先完成同一分路应用再调用原有保存动作，失败不进入保存；取消文件保存框保留已应用的编辑。源文件覆盖限制不变。

## 轨道写入和总线

每轨底部的「应用效果组」在后台处理本轨串联插入，包含插件参数自动化并补偿各级固定延迟。成功后替换本轨当前范围的音频并清空插入栏。推子、音量补偿线、Solo/Mute 和 Master 保持独立。即使本轨静音也能写入。再次写入以上次结果为输入。中途停止或插件失败会保留轨道数据和插入。

响度表上方的 Master 插入栏作用于三轨混音，支持 AU/VST3、编辑、调整顺序、旁通或移除。试听和正式应用均在总线后做选区边缘过渡。

按 ⌘Q 会取消分路后台工作，丢弃草稿，回收当前进程持有的插件子进程和私有临时目录。主波形有未保存剪辑时提示保存、取消或放弃。保存只写主波形，取消保留草稿和剪辑。

静音轨进入 Solo 时会解除静音，退出 Solo 后恢复之前的静音。独听中主动按 Mute 则结束该轨 Solo 并静音。多轨可同时 Solo。交互参考了 Ardour 的 Solo 覆盖静音选项。[Ardour 手册](https://manual.ardour.org/mixing/muting-and-soloing/)

## 自动化及时间

- 三个静态推子以中点为 0 dB，顶部为 +12 dB，底端为真静音。下半行程的中点约为 −8.3 dB，向底端衰减逐渐加快。双击回零，滚轮步进 1 dB，Shift＋滚轮步进 0.1 dB。旧预制超过 +12 dB 的静态推子载入时取 +12 dB。补偿线仍可独立绘制到 +18 dB。
- 节点以当前处理片段的整数帧保存，界面显示原音频秒数。插入排序、同帧替换、拖动邻点限位；没有节点时使用基值，端点外保持最近节点。
- 音量逐样本按dB线性插值。AU参数每16样本设置，兼容不支持ramp的AU；VST3发送sample-offset参数队列，每16样本及块末取点。枚举值离散，不宣称所有插件均按样本精确响应。
- 当前是手绘/数值编辑自动化，没有Touch/Write/Latch录制。统一参数列表保留；插入旁的“编辑”打开AU Cocoa或VST3 IPlugView厂商界面，AU无自定义界面时使用系统通用参数界面。

## 播放中调节

每轨优先读取本轨已写入效果的波形，否则读取源音频。直通路径从播放光标读取。每条有效效果链由独立进程持续处理，按插件顺序逐个补偿报告的固定延迟。每个插件保留跨块状态，在尾部送零补齐最后一帧。音频块经过轨道推子、补偿线和 Mute/Solo 后相加，经过 Master 插入链，再进行选区边缘平滑并送到电平表和播放器。

插入或修改效果器后，后台从光标附近预热。常规效果轨缓存约一秒后续音频，打开编辑窗口的效果链把预读目标缩短到 512 帧，并保留近期音频供回放。静音轨可以后台准备，按空格时仅可听效果轨参与首块等待。定位到缓存外会从新位置前方最多约 250 ms 开始预热。具有长记忆的混响、压缩释放等可能在跳播起点与从头连续播放产生不同的尾音。静音、Solo 和推子延续 10 ms 平滑。修改插件链时，当前声音持续播放，新链在同一时间位置就绪后做 15 ms 过渡。

点击＋出现临时插件列表。单击选择，回车或双击插入；点击列表外可继续操作。新增插件自动开窗，标题标明轨道、插入序号和名称。轨道和 Master 均可用旋转 35° 的方形 e 按钮打开所选插件。多个窗口维持浮动层级，并错开初始位置。点击已打开的插入会把对应窗口带回前面。点击波形空白处可继续在新位置试听，暂停时可先定位再继续。切换旁通、Mute、Solo 或推子时可以保留插件窗口。窗口中的空格播放或停止，逗号暂停或继续，输入文字时保留文字编辑快捷键。

厂商窗口的公开参数随调节传给试听进程，已有自动化的参数按轨道曲线播放。插件窗口从该插入点接收试听音频供分析显示。只在厂商私有状态中保存的设置在操作结束后读取，发现变化时后台更新效果链。保存预制、写入本轨或应用混音时会读取完整插件状态。⌘W 关闭插件窗口并保留设置，取消分路则丢弃草稿。

## 插件进程

ShengkePlugin只在用户显式插入时加载插件。主程序只扫描元数据，读取参数和渲染在独立进程执行。试听通过本地 socketpair 交换有界 PCM 块，正式应用继续使用私有临时目录中的浮点 PCM。任务结束后清理临时文件。超时/异常退出不替换当前文档，取消终止子进程且过期结果不能提交。普通插件进程不具备安全沙箱保证；隔离主要用于保护编辑进程不随插件崩溃。

支持本机架构的AU效果器和VST3效果器；VST3工厂内多个Audio Module Class可选。VST2只列清单；不提供MIDI/乐器、侧链、多主输出或自定义目录管理。要求主输入/输出与文档单/双声道匹配；插件加载失败明确报告，不当作旁通成功。

每个插入先恢复完整状态和初始参数，再读取延迟；处理补齐延迟尾部并移除延迟，之后才送下一个插入，三轨对齐且总帧数不变。处理过程中动态改变延迟时失败并保留当前音频，暂不重建动态延迟图。尾响限于原处理区间，不延长歌曲。混合结果再按原规则与原声做内部15 ms互补余弦边缘过渡，范围外原样。

## 事务与保存

后台返回完整且有限的浮点结果后，主程序才生成Document并一次提交。试听走既有AVAudioEngine，不提交；应用、边缘和混合一起撤销/重做。相同输出不新增历史。取消不动当前音频，源文件仍由原有三个保存动作管理。

「保存分路预制」只需命名，重名时明确替换。内建列表读取 Application Support/WaveStudio/分路预制 中的 .skbranch 文件，点名称即可载入。另有「从其他位置载入…」供旧文件使用。包括三个静态推子、Solo/Mute、三轨与 Master 的插入顺序、旁通、公开静态参数和AU ClassInfo／VST3 component与controller完整状态，不包含音频、自动化节点或时间长度。载入前验证结构及所需插件，失败保留当前设置；确认后仅载入草稿，仍需应用才修改音频。载入保留当前补偿线；同槽位同插件同参数的当前自动化保留，新插件不继承旧插件节点。插件引用的外部采样/IR资源由插件管理。当前为预制 version 3、内部图 version 5。读取 version 2 时 Master 为空；旧version1预制只取静态基值作为推子，丢弃其时间节点。菜单“工作流”的通用管理入口保持原状。

插件编辑也在独立进程内，保留已有自动化节点，仅更新静态基值及完整状态。VST3模块保持映射到单次任务进程退出，以免Cocoa延迟释放的界面对象在代码卸载后崩溃；关闭后销毁界面及实例。SDK新增GUI接口和尺寸校验头，仍固定同一3.8.1提交。

## 依赖与验证

VST3接口取自Steinberg官方3.8.1，commit 4f547e8e102b47de4a8b8aaf343c73b700786372，MIT。只纳入使用接口及递归依赖、FUnknown/UString实现；未修改SDK算法，末尾空行规范为单个换行。版本、哈希和许可证见ThirdParty/vst3。AU使用系统AudioToolbox。

官方接口依据：[VST3参数通信](https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Communication.html)、[ProcessData](https://steinbergmedia.github.io/vst3_doc/vstinterfaces/structSteinberg_1_1Vst_1_1ProcessData.html)、[Apple参数调度](https://developer.apple.com/documentation/audiotoolbox/audiounitscheduleparameters(_:_:_:))。

0.19.0历史音频16项和原生UI37项通过，包括真实Apple Dynamics Processor与本机FabFilter Pro-Q 4的处理和自动化；后者不是源码依赖，不随应用分发，缺失时对应检查明确跳过。测试使用合成音频、隔离设置、静音监听，检查客观信号而非真实歌曲听感。任意其他AU/VST3、授权界面、动态延迟和硬件组合未全面实测；旧双路压缩器测试作为历史证据保留在本地记录，不再作为当前功能。

0.20.0仅检查空白Key创建及主窗口模式关联交互，未重复上述插件/DSP矩阵；当前记录见VERIFICATION。

0.21.0历史检查见[验证范围](VERIFICATION.md)。本机FabFilter Pro-Q 4 AU/VST3原生窗口实际添加并拖动EQ节点，关闭后重新加载完整状态得到约+4.53/+4.58 dB的对应正弦增益；厂商界面与音频状态均已核对。未扩展为任意插件兼容认证。

## 0.22.0 补偿显示和电平

静态推子与音量补偿线分别控制、相乘；推子不写入时间节点。每轨增加2个设备像素宽电平表，读取实际送入播放缓冲的各轨post-FX/post-gain峰值，随播放位置消费，保留短峰并衰减；暂停和停止清空。静音过渡后电平归零，Solo关闭其他轨；插件切换期间读取实际过渡信号的峰值。

轨道波形预览使用本轨当前音频样本乘推子与补偿包络；样本级缩放精确，缩略时在包络节点间取峰值上界，不表示插件后的全曲波形。默认单轨的补偿线使用同一dB插值/零点坐标。0.22.1起拖动同步更新声音、主波形和总览，松手从保留源数据后台渲染变化范围一次，未变片段共享存储，避免每次移动节点复制整曲。音频与可编辑曲线一同进入撤销历史；Key/标记更新保留曲线，破坏性音频编辑写入已有补偿后归零，撤销可恢复。

单轨普通播放使用512帧连续缓冲；参数变化在新缓冲中做10 ms线性振幅过渡，不停止播放器。待执行移调的预听使用同一线程安全底稿读取器，补偿在Stretch和限制器之前，DSP状态不重置，保留其算法前瞻延迟。松手后的最终音频在后台生成，主线程只提交完成结果；并发完成的Key/标记结果合并保留。停止、暂停及循环继续沿用现有播放方式。

界面与状态接口依据：[Steinberg IPlugView](https://steinbergmedia.github.io/vst3_doc/base/classSteinberg_1_1IPlugView.html)、[Apple CocoaUI](https://developer.apple.com/documentation/audiotoolbox/kaudiounitproperty_cocoaui)、[Apple ClassInfo](https://developer.apple.com/documentation/audiotoolbox/kaudiounitproperty_classinfo)。

0.23.0：Option/Alt按住显示橡皮擦，点击节点删除；空白点击不编辑、不停播。最右侧的总混音LUFS表在分路模式常驻，读数包含推子、Mute/Solo、补偿和处理效果，位于监听音量之前。

## 宿主实现参考

Tracktion Engine 的播放上下文、插件节点和汇总节点提供了时间线、插件生命周期与延迟对齐的完整参考。声刻使用原有 C++ 宿主实现固定三路，按块向前读取文件中的音频，补偿每个插件报告的延迟后再混合。[播放上下文](https://github.com/Tracktion/tracktion_engine/blob/691df2a80294ac331a3e09c0a4b6db1d53ef8d72/modules/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp) · [插件节点](https://github.com/Tracktion/tracktion_engine/blob/691df2a80294ac331a3e09c0a4b6db1d53ef8d72/modules/tracktion_engine/playback/graph/tracktion_PluginNode.cpp) · [汇总及延迟补偿](https://github.com/Tracktion/tracktion_engine/blob/691df2a80294ac331a3e09c0a4b6db1d53ef8d72/modules/tracktion_graph/tracktion_graph/nodes/tracktion_SummingNode.h)

Carla 的插件桥接展示独立进程、音频数据及控制通信的职责。Ardour 的推子实现展示如何将物理行程与增益通过可逆曲线关联。声刻的中点和上限沿用本产品交互约定。[Carla 插件桥接](https://github.com/falkTX/Carla/blob/main/source/backend/plugin/CarlaPluginBridge.cpp) · [Ardour 推子曲线](https://github.com/Ardour/ardour/blob/45485b915ab88d75460584efdd63b6b9bcf9cd98/libs/pbd/pbd/control_math.h)
