# SodiumNR 独立 DX11 运行库

此路径由 SodiumXIV 宿主驱动，适用于 Windows x64。它不注册 ReShade 插件，不安装游戏 NGX 全局钩子。主插件必须在已有 NGX 调用点转发事件。不要与 Generic 同时处理同一帧。旧插件仍可按 [SODIUM.md](SODIUM.md) 单独构建。

## 构建与测试

使用 VS 18 Build Tools、Windows SDK 10.0.26100.0、Python 3、Git 和 .NET 10。首次执行 prepare.cmd，通过本机 10808 代理拉取固定版本依赖。依次执行以下命令。

    .\prepare.cmd
    .\standalone.cmd
    .\smoke.cmd
    .\build.cmd
    .\test.cmd

独立产物是 out/SodiumNR.dll。桥接库单独使用 standalone.rc 中的文件版本，更新前同步调整版本号。发布到 FirstMelody/SodiumNR 时使用对应的 vX.Y.Z 正式标签和 SodiumNR.dll 附件。对应的 C# 文件为 SodiumNRHost.cs 和 SodiumNR.cs。最后两步构建旧插件并运行控制和托管回归。standalone.py 将上游头文件生成至 out/core，替换日志、配置、私有队列提交跟踪和截图线程所有权。仍需编译期 ReShade SDK、ImGui 声明和 RenoDX 工具头。运行时不需要 ReShade、ImGui 或其配置文件。专有模型和运行库均不包含在仓库内。

## 宿主约定

所有导出使用 SodiumNR_ 前缀、Windows x64 ABI。C# 适配器使用绝对路径加载，单实例。先在渲染线程调用 Start(immediateContext, profileDirectory, optionalSourceIni)。目录必须是单独可写的绝对路径。首次启动可从明确指定的 UTF-8 INI 的 [RenoDX.DLSS5] 读取，后续使用该目录的 SodiumNR.ini 中的 [SodiumNR]。仅导入可信配置，NRRuntimePath 会决定加载哪个 DLL。相对路径以独立目录为基准。配置按行解析 key=value，启动和每次成功提交设置时以临时文件替换自有 INI。写入失败时保留原设置并返回失败。退出时不再依赖 Stop 保存设置，日志写入 SodiumNR.log。同一执行位置支持 1 至 4 遍推理。v10 未识别键仅透传。没有后台监视配置文件。

- Probe 可在首次评估前调用一次，分配私有 D3D12 桥、共享 FP16 纹理和围栏，验证互操作。它不加载模型。正式使用可跳过此探针。
- 每个渲染帧开始调用 Frame 一次，或在游戏 DLSS 路径调用 BeginEvaluation 代替 Frame。后者返回 0 时直接执行一次原始评估，返回 1 时经过 Evaluate。两者均驱动回收、计时和热键。NGX D3D11 创建 DLSS 成功后将同一 handle、feature、参数指针传给 Created。销毁前调用 Releasing。仅传入有效的 NGX C++ 参数对象。
- Evaluate(ctx, handle, parameters, original, data) 包裹真实评估。original 是返回 NGX 结果的同步非托管回调，参数为 data。回调必须使用传入的同一参数块执行原始评估，禁止绕回包装器、抛异常或重入生命周期。原始评估由此入口转发，宿主不要再调用一次。缺失资源、错误上下文和桥忙时保留原始调用。
- Control(null, out status) 查询，Control(config, out status) 提交。沿用 v1 表，字段和能力参考 SODIUM.md。切换只在下一次评估或独立 Present 的边界应用。Committed 只说明已应用设置，实际工作检查 Delivered 和 Sample。模型键由独立批量接口管理。
- Present(Surface) 是显式选择的最终呈现入口，同一帧不要再用 Evaluate 注入。传入渲染完成且可写的颜色纹理、同设备且同步的 Game/FG 引导和正确的运动缩放、尺寸、NGX 标志、重置位和倍率 1 至 8。Encoding 1 对应 SDR RGBA8/BGRA8，2 对应 PQ RGB10A2，3 对应 scRGB FP16。无匹配引导时传空，未交付时保留原图。宿主负责选择该入口，控制表 Before 只描述 NGX 顺序。
- Offline 使用单独的可写目标和同格式冻结源，不能传交换链。提供静态引导。同步执行，调用前暂停实时注入。可传无重入的取消回调，非零表示结束。返回成功遍数，只有达到配置值才采用目标。未完成时继续使用源。与实时路径共享设备及部分状态，建议隔离会话。
- BackgroundDelay(studio,fg) 返回宿主应在设备锁之外等待的毫秒数。studio 仅在宿主工作室前台时为真。离开时传 false 重置节奏。
- 退出、设备重建和换 DLL 前，先停止事件并等待所有回调退出，调用 TryStop。失败时保留实例并稍后重试，禁止强制卸载。成功后再建立新实例并补发仍有效的创建事件。无终结器自动卸载。禁止在 DllMain 中执行启动或停止。

## 41 项核对

| 键 | 实现和验收 |
|---|---|
| NRDiagnostics | 控制信息级日志，警告和错误保留。已验证日志生成，未复刻 v10 报告系统 |
| NRDirectFinalWrite | HDR FP16、整面、UAV、无抓图且描述符稳定时，原 commit shader 直接写目标，其他情况沿用拷贝。编译通过，未验证图像 |
| NROfflinePasses | 冻结输入反复推理，保留模型历史，预热不计，默认 250，独立版限制 1 至 4096。尚未验证实际收敛与取消 |
| NRPresentFgMotion | 0 优先游戏运动，缺失时退回 FG。1 要求 FG。由宿主提交匹配引导，未验证真实插帧 |
| NRPresentNonBlocking | 独立 DX11 Present 在生命周期锁或上次 GPU 提交繁忙时跳过。其他驱动调用仍可能等待，未覆盖 v10 D3D12 Present |
| NRPresentSdrBlackCorrection | 仅在 Present 启用上游 SDR 分块黑位恢复。取决于 codec 和 NRSdrBlackRestore，未验证与 v10 像素一致 |
| NRRuntimePath | 选择独立运行库路径，缺失文件回退已验证。FP16 模型推理待测 |
| NRShotKey | 映射至上游截图热键，沿用前台检查和捕获流程，退出时 join 工作线程。已验证迁移，未实测截图 |
| NRSleepMode | 工作室前台默认 2 fps，模式 1 无插帧时 1 fps。其他模式退回 2 fps，未实现最小化。已测试返回延时 |
| NRVulkanPresent | 保留值。独立 DX11 无 Vulkan 设备、引导或呈现队列，不支持 |
| 下列全部 31 个 NRModel 键 | 指定 FP16 模型可调整，重载 SodiumXIV 后生效 |

### 模型权重与多遍推理

本机只读检查 Generic v10 缓存和 FP16 DLL。使用已安装的 pefile 可复核，不执行 DLL。

    python -X utf8 audit_model.py <ini> <runtime> --generic <generic>

FP16 SHA256 为 CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED。RT_RCDATA/WEIGHTS_HT 共 147695410 字节，读到 153 条记录，长度和容器尾部吻合。仅此版本允许修改。按层名和层内相对位置分别读取 FP16 权重与 FP32 查询缩放。独立版只修改本次加载的模型数据私有页，不更改磁盘上的 DLL。模型共享、布局不符或所需方向数据缺失时放弃整批权重。释放时还原原始字节。三项独立方向使用 StageSodiumNR.ps1 从本地已知版本的旧插件读取的 directions.bin，不随插件分发。

SodiumNR_SettingsV1 读取或批量提交 102 项，每行 68 字节。NRPasses 选择 1 到 4 遍，同一时刻只在超分前或超分后执行。每遍独立控制强度、迁移与色彩，关闭跟随第一遍后可调整该遍的风格、结构和遮罩。遍数与普通设置在下一帧生效。提交模型参数后需重新加载 SodiumXIV。正常卸载写入 INI。SodiumNR_ModelState 返回 0 原始、1 等待加载、2 已写入、3 等待重载、-1 不支持。未初始化便保留在进程中的运行库需要重启游戏。

    tests\model.cmd <本地运行库绝对路径> <directions.bin 绝对路径>
    smoke.cmd <本地运行库绝对路径>

前者验证 31 项逐项变化和组合后逐字节还原。后者用真实 DX11 设备及模拟 NGX 参数验证转发、持久化、未初始化模型的共享保护。测试不衡量真实推理画质。

| 键 | 对应位置 |
|---|---|
| NRModelChromaDirection | 首层学习方向及归一化系数 |
| NRModelDecoderBroadQGain | 对应注意力块的 Q 缩放 |
| NRModelDecoderEntryQGain | 对应注意力块的 Q 缩放 |
| NRModelDecoderFineQGain | 对应注意力块的 Q 缩放 |
| NRModelDecoderMediumQGain | 对应注意力块的 Q 缩放 |
| NRModelDecoderSkipGain | 解码器跳连合并权重 |
| NRModelEncoderDeepQGain | 对应注意力块的 Q 缩放 |
| NRModelEncoderShallowQGain | 对应注意力块的 Q 缩放 |
| NRModelFullLowGain | 第 70 块全分辨率合并权重 |
| NRModelFullSourceGain | 第 70 块全分辨率合并权重 |
| NRModelGlobalAttentionQGain | 对应注意力块的 Q 缩放 |
| NRModelHistoryHeadGain | 颜色或历史输出头 |
| NRModelLateAttentionGain | 中后段注意力权重 |
| NRModelLumaDirection | 首层学习方向及归一化系数 |
| NRModelMaskSensitivity | 输入层学习权重，通道 10 至 14 |
| NRModelMidAttentionGain | 中后段注意力权重 |
| NRModelNoiseDirection | 首层学习方向及归一化系数 |
| NRModelRgbHeadGain | 颜色或历史输出头 |
| NRModelSkinSensitivity | 输入层学习权重，通道 10 至 14 |
| NRModelSkip128Gain | 解码器跳连合并权重 |
| NRModelSkip256Gain | 解码器跳连合并权重 |
| NRModelSkip512Gain | 解码器跳连合并权重 |
| NRModelSkip64Gain | 解码器跳连合并权重 |
| NRModelStructureOffset | 首层学习方向及归一化系数 |
| NRModelStructureSensitivity | 输入层学习权重，通道 10 至 14 |
| NRModelStyleOffset | 首层学习方向及归一化系数 |
| NRModelStyleSensitivity | 输入层学习权重，通道 10 至 14 |
| NRModelToneOffset | 首层学习方向及归一化系数 |
| NRModelToneSensitivity | 输入层学习权重，通道 10 至 14 |
| NRModelVitAttentionResidualGain | 全局 ViT 残差缩放 |
| NRModelVitFfnResidualGain | 全局 ViT 残差缩放 |

## 验收范围

RTX 3070 Laptop（10DE:249D）上成功建立 DX11 硬件设备和私有 D3D12 桥，创建共享 FP16 纹理、深度转换着色器并验证双向围栏。真实 DLL 连续 3 次装卸、12 次模拟 NGX 原调用、配置只读迁移和持久化通过。未加载 ReShade，导入表检查通过。旧控制测试另含 32 次测试 DLL 重载。FXC 仍提示上游 X3571 和 X4000。

此验证未加载专有模型。下一步在隔离客户端分别验证 FP16 运行库成功初始化、前后置重建、实际推理尺寸和 GPU 时间、动态场景拖影、截图、直接写入与拷贝逐帧差异、FG 引导匹配及带未完成工作的退出重载。没有 FFXIV 实机性能结论。
