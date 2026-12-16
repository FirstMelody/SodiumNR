# SodiumNR · FFXIV DX11 实验分支

基线为 [RenoDX-DLSS5-Generic rc10-stages1](https://github.com/Yukikaze20170315/RenoDX-DLSS5-Generic/commit/c3dc63c83aebf3866091e8734a879f05813406ad)，保留原始提交、LICENSE 和源码版权。该分支在 v8.5dev 之后提供 Render / Upscaled / Present 独立阶段。核对公开 heads 和 tags 时未找到 Nexus 1.3.0 的 v10.8.0 对应源码。不要把这个实验版本当作其等价替换。

## 本地构建与离线验证

在 PowerShell 依次运行以下命令，任一步失败即停。需要 VS 18 Build Tools x64 C++、Windows SDK（本机 10.0.26100.0，含 FXC）、Python 3、Git 和测试用 .NET 10 SDK。

    .\prepare.cmd
    .\build.cmd
    .\test.cmd

prepare 使用 127.0.0.1:10808 和 [RenoDX bfdb52d](https://github.com/clshortfuse/renodx/commit/bfdb52d3c75a943690ab8eb9e6716bc2ed509492) 的子模块锁定版本。依赖位于 .build，生成文件位于 out，均排除在提交外。只构建 DirectX 着色器，Vulkan 初始化已关闭。sodium_compat.hpp 补齐缺失的 COM 身份与 Detours 事务辅助函数。事务冲突返回失败，不等待外部事务。需要实机确认代理对象识别、队列跟踪与其他插件共存。FXC 在上游 v6_common.hlsli 报 X3571 和 X4000，需实机检查暗部、异常颜色和 ResolvePixel 分支。

实际产物为 out/renodx-dlss5.addon64。测试检查实际 PE 导出，并独立测试控制状态机、非法批次、并发写入、重叠调用、GPU 未就绪延期、过期样本和生命周期。C# 测试在独立进程加载 out/fixture 下的同名测试 DLL 32 次，勿部署 fixture。没有在游戏或 ReShade 中加载实际产物。

## 调用约定

仅支持 x64，ReShade 配置 [RenoDX.DLSS5] 下指定 DX11Source=native。使用单阶段单层配置，不要与上游面板、快捷键或其他写入方混用。新设置只在内存生效。启动多层、Present、比例低于 0.5 的配置不在适配器支持范围内。首次有变更的提交会替换整套阶段计划。上游 UI 自行变更不会同步回本接口。

- SodiumNR_GetApi(1) 返回 sodium.hpp 的 Api。能力位 1/2/4/8/16 分别表示开关、顺序、工作分辨率、尺寸和 GPU 耗时。Running 表示控制已初始化。驱动、模型和 GPU 计时可用性需观察 Delivered、Sample 增量。
- SodiumNR.cs 为独立适配器。宿主先识别已加载的可信提供方，再调用 TryAccess(expected, null, out status) 或传入完整 Config。按次引用模块并释放，禁止缓存表地址。旧包不提供此导出时保留原调用链。SodiumXIV 的 NrMaster 固定校验旧包 SHA256，NrApply 也单独排除 NeuralUplift，后续接入应在二者之前按提供方分流，保留旧版校验。
- Enabled、Before、Follow 为 0/1，Scale 为 0.5 至 1。Before=1 在游戏超分前处理，固定比例以输入颜色为基准。Before=0 以超分结果为基准。Follow=1 优先使用游戏引导尺寸。旧版 RenoDX_NR_GetControlApi(1) 只公开这四项，逐项写入可能跨帧，建议使用完整提交。
- Requested 是最新请求，Committed 是已发布配置。每次 Present 后首次外层 DX11 NGX 评估尝试切换。上次桥接提交尚未完成时跳过 NR、照常执行游戏调用，下帧重试。关闭可直接停止注入。配置代数和历史重置触发上游特征重建，尺寸立即提交。保留上游失败退避、资源退休和退出排空逻辑。提交成功不保证推理成功，也没有自动恢复旧配置的机制。
- WorkW/H 与 TargetW/H 来自最近一次实际模型执行且桥接交付成功的工作尺寸及该阶段目标。Skipped 包含预热、拒绝和延期。NRCostMeter=1 开启采样。ModelUs 是 GPU 模型执行微秒，TotalUs 是测量区间微秒，不含完整跨 API 同步。只消费配置已提交且 Sample 新增、TotalUs 非零、Delivered 有增长的样本。旧配置异步读回会丢弃。动态尺寸变化时计时和最新尺寸未必来自同一帧，稳定后再调度。

## 隔离实机验收与回退

1. 保留 Nexus 1.3.0 / Generic v10.8.0、原配置及 RTX 3070 Laptop FP16 运行环境。仅在授权隔离副本中冷启动测试，一次只启用一个同名插件。此仓库不提供模型、专有运行库或加载器。
2. 确认加载路径、文件哈希、native 路由、日志和 ABI。先关闭 NR 检查原 DLSS，再测试后置 100%、后置 66%、跟随输入和前置跟随。每项检查请求代数、实际尺寸、模型计时、画面、运动残影和 UI，反复切换并记录帧时间。
3. 验证切场景、分辨率变化、窗口切换、模型缺失和关闭再启用。遇到黑屏、持续延期或设备移除即停止。只在宿主明确支持且回调和 GPU 均排空后测试插件重载，禁止主动 FreeLibrary 正在工作的插件。实际卸载安全性、重载、FP16 兼容和性能尚未实测。
4. 退出隔离客户端，复原原插件和配置再启动。当前仍依赖 ReShade 的注册、设备事件、配置、界面和 Present。控制层及托管适配器可独立测试，尚无独立注入器。
