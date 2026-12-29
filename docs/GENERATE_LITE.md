# Qwen3.8 Lite 的 generate.cpp 阅读与裁剪地图

> 本页保留第一次裁剪前的行号。当前代码请看 [Lite 入口导读](LITE.md)。

基线为 `trim/qwen38-4090d-9950x` 的 `90c9d6fe30147bba789fbdcbbe5b9e16c8edd4bc`。下文行号均指 [generate.cpp](../engine/src/program/generate.cpp)，Git blob 为 `66e8342e7d88dcf6486262aaea62c70f77bf2ad4`。变动后请用表中的符号定位。本文只分析，尚未删除实现或对候选版本做运行验证。

**第一刀建议只收窄到常驻服务。** 保留版本、能力查询与帮助，在正常推理路径强制要求 `--serve`。接着移除独立命令行生成分支。先不要碰模型计算、专家存储或并发结构。这样既能缩短入口，又有明确的可验证边界。

## 读一次请求

[构建目标](../engine/CMakeLists.txt#L426) → 4193 CUDA 入口 → 4469 Options → 4705 识别 --serve → 6980 原生包检查 → 16589 服务作用域 → 22025 READY → 26764 请求循环 → 27245 识别 GEN → 30819 一条 Prefill 路径 → 34204 生成循环 → 34925 选择验证路径 → 35197 发 token → 35849 DONE → 36247 统计 → 等待下一条请求。

这是静态导航。Prefill 会受前缀复用、分块和请求类型影响，验证器也有多条路径。没有逐行跟踪证明每个请求命中所有锚点。不要把 36743 的 prefill.run 或 38119 的生成循环当作本次 API 的入口。

### 边界和证据

- 目标是 Windows x64、单张 4090 D（sm_89）、9950X、64 GB、Qwen3.8 Flash Next IQ2_XS。首版按一个活动文本请求设计。多用户、视觉、多卡、MTP 和 DFlash2 均为候选裁剪范围。保留连续多轮对话和取消。仅服务模式是本报告的设计建议。
- 本机已跑通的 trim 启动参数见下。路径占位符按本机替换。记录取自相邻工作区 `../qwen38-review/engine-512.log` 第 1 行。它引用的是原基线二进制，不能直接用于证明 lite 已通过。

```text
strata.exe --serve --pack <pack> --native <shard1> --ple-gguf <shard2> --expert-profile <profile> --expert-cache auto --prefill auto --spec 2 --spec-min-p 0.5 --max-context 32768 --kv int8 --resident-experts --vram-reserve-mib 1536 --suffix-draft 0
```

- 同一份日志第 9–13 行记录 PLE 和 IQ4_XS 输出头，第 38–41 行记录 CPU 分担和内存中的专家补集。第 109–112 行的请求输入 982、生成 512、草稿 0、专家缓存命中 92.9%、RAM 驻留专家 22.47 GiB。只代表该次请求。没有测满 32K，也没有验证所有回退路径。
- 完整 main 与 trim 的本文件 blob 相同。目录裁剪没有缩短这段程序。条件编译已排除的源码只影响维护范围，不能据此推断运行速度或显存变化。

## 全文件功能分区

每行表示一段连续源码的主要职责，含首尾。**候选**表示满足条件后可移除，**拆**表示有共享状态需要先提取，**简**表示可固定策略或缩小输入范围，**留**表示先保持现有行为。混合区间不能整段删除。

| 行号 | 处置 | 定位及职责 | 依赖和裁剪条件 |
|---|---|---|---|
| 1–1056 | 简 | 头文件、平台声明、崩溃处理、环境开关、pin_blobs、resident_stage_swaps | 只清理确定未编译的后端。Windows 锁页、驻留交换和错误路径仍有用 |
| 1057–1882 | 拆 | Options、usage | 字段同时用于参数解析、自动决策、错误报告。先做支持参数清单，再同步删帮助和解析 |
| 1883–1972 | 简 | LookupMask、chain_tail、parse_i64_list | 推测查找可退场，列表解析还被能力查询使用 |
| 1973–2149 | 留 | Drive、drive_pool_multi_impl、SplitDrive、GpuStage | 单卡仍需 Drive。先固定 18328 的选择，再删跨设备包装 |
| 2150–2865 | 简 | 内存、磁盘、WDDM 探测、异步换入及诊断 | 拆平台诊断，保留显存压力、读盘和交换同步 |
| 2866–3152 | 拆 | JobThread、CheckpointPool、StageThreads | 先区分后台作业、会话保存和多卡线程。不能按线程名一并移除 |
| 3153–4189 | 简 | 控制向量、PCIe 探测、PcieAuto、NibbleCache、PLE、草稿辅助、GPU 错误 | 基线用 PCIe 和 PLE。确认权重分布再清掉特殊重排 |
| 4190–4468 | 拆 | CUDA main、早期查询、平台引导 | 保留 --version、--families、--geometry、--expert-support 和帮助。4190 的 HIP 分支与文件尾成对处理 |
| 4469–5140 | 拆 | 参数装载、--serve、启动检查 | 把纯参数解析与设备操作分开。拒绝不支持的输入，不静默改行为 |
| 5141–6016 | 简 | 后端默认值、设备选择、跨卡策略、模式校验 | 限定单卡仍要正确选择 CUDA 设备，保留 sm_89 默认值及失败诊断 |
| 6017–6823 | 简 | KV 格式、suffix、RoPE、CPU 设置、PCIe 预算 | 固定 INT8 前检查状态协议和缓存格式。保留 6780 pcie_balance |
| 6824–7408 | 留 | ModelGeometry、native_embed、WeightTable、NativeDense | 第一片、索引、模型形状和张量布局一起校验。6980 要求 spec 至少为 2 |
| 7409–8001 | 留 | SessionState ss、Doorbell、wire_ple | 第二片有独立读盘路径。7955 是非后续阶段的接线点 |
| 8002–9655 | 拆 | split-skip-if-fits、草稿预算、load_stage_weights、切层规划和权重重载 | 保留主卡预算与单卡分支。检查 stage_of、共享配置及 9325 的另一处 wire_ple |
| 9656–10715 | 简 | 会话尺寸、KV、批量行数、resolve_groups_auto | 限定一个请求前检查 10128–10615 的 batch 改写。不能只改默认字段 |
| 10716–11298 | 拆 | MtpDrafter、Dflash2Drafter、NativeHead | 11187 NativeHead 属于主模型。先解除共享输出头及预算依赖 |
| 11299–11966 | 留 | CPU 专家池、FileExpertSource src、ExpertSource* srcp | 保留 GGUF 读取、CPU 路径和资源所有权。其他来源待绑定确认 |
| 11967–13897 | 留 | ExpertCache xcache、显存规划、12916 profile 填充、13757 启动检查 | 自动容量和内存余量随其他应用变化。不要硬编码本次缓存槽位 |
| 13898–14253 | 拆 | PeerExperts、Drive、refresh_file_tier、命中回调 | 清除 peer 时仍保留 13918 Drive 及 14088 命中路径 |
| 14254–14812 | 简 | SessionGraphs、输入与输出头、采样、计时和临时区 | 逐项检查服务引用后清理独立测量及命令行专用对象 |
| 14813–15254 | 留 | 管道协议注释、lend_slots、plan_lend、host_plan_chunk | Prefill 借用缓存空间，主机 RAM 也参与预算 |
| 15255–15772 | 拆 | kvg_start、kvg_ensure、kvg_trim 等弹性 KV | 34882 生成阶段仍检查扩容。固定 32K 上限不代表已经静态分配 |
| 15773–16588 | 留 | 驻留补集、异步自适应、分块与 CPU 分担 | 保留单卡下的 RAM 容量与借还约束 |
| 16589–17624 | 拆 | 服务作用域、PfPart、init_prompt_paths | 保留主卡 Prefill 对象及其绑定。提取后注意引用和对象寿命 |
| 17625–18446 | 拆 | Verifier、DF2 taps、验证计划、win_pool_fn、流水线 | 保留主 ver 和单卡回调。先确定实际执行计划再缩减其他验证器 |
| 18447–19533 | 拆 | 会话复用、spill、park、active_ss | 单请求仍有历史上下文。先区分当前会话、停放会话与磁盘快照 |
| 19534–20301 | 留 | 请求计时、checkpoint_at、PCIe 反馈 | 同步、前缀恢复和带宽估计共同影响后续请求 |
| 20302–21419 | 留 | AdaptFenceFree、apply_pending、adapt_tick、adapt_quiesce | 交换队列与 GPU 事件必须先完成，才能重用槽位或释放源内存 |
| 21420–22024 | 拆 | StdinShared、后台读线程、next_line、预热 | 21486 detach。保留线程可见的共享对象、STOP、EOF 与错误传播 |
| 22025–22469 | 拆 | READY、草稿策略、graph_fits、VRAM 控制 | 已向客户端声明 stop、hold、holdb。改能力前同步 Python |
| 22470–23820 | 拆 | BSlot、KV 统计、单槽复制、Shared KV、非阻塞读入 | sample_main_kv_stream 和主会话资源管理混在其中 |
| 23821–25377 | 候选 | batch_step，多请求生成调度 | 先解除 26781、28253、30873、31339、31509 的调用 |
| 25378–26763 | 候选 | PGroup、跨阶段 pump、pipe_drain | 26781、28253、31205、31327、31399 等仍调用 pump。删除前要替代等待和排空 |
| 26764–27243 | 拆 | 请求循环、next_line、BGEN 重写、VRAM、SAVE、RESTORE | 保留普通等待和关闭语义。未支持命令必须明确失败，不能丢失响应 |
| 27244–27894 | 简 | GEN、GENI、采样、图像解析、请求资源 | 保留文本 token、长度、采样和错误处理。移除 GENI 要同步声明不支持图片 |
| 27895–29478 | 拆 | tokens_match、前缀选择、恢复与借用 | 先证明两轮对话及不同会话不会串状态，保留失败时重新预填充 |
| 29479–29964 | 留 | read_windows、refill_issue、refill_wait | 保留短输入路径与缓存归还，独立剥离流水线变体 |
| 29965–30833 | 拆 | lend、read_part、并发合并、prepare_piece、sp.run | 单请求还需要切块、回滚和显存借还。30819 是常规调用锚点 |
| 30834–31542 | 拆 | run_conc、give_way、分段读取、并发让步 | 先移除对 batch_step 和 pump 的依赖，保留普通读取与中断 |
| 31543–32395 | 拆 | 直接槽、CoBgen、首 token 与合并处理 | 留意 31817–31818 也可输出 T 和 DONE。不可只检查末尾输出点 |
| 32396–32558 | 留 | PendingCapture、emit_token、cap_now | 保留采样结果、停止条件与逐 token 输出 |
| 32559–33393 | 拆 | pl_ran、流水线模式、跨阶段验证与采样 | 清理前确认 34204 的入口和 35581 的收尾仍然匹配 |
| 33394–34203 | 简 | sfx_propose_once、DF2 链、直接槽 MTP 状态 | 禁用草稿后仍需检查窗口长度、第一步输入和回滚 |
| 34204–34924 | 留 | 生成循环、窗口、专家交换、KV 容量和 decode_pool_fn | 只删除已隔离的候选生成逻辑。普通窗口也用专家回调 |
| 34925–35196 | 留 | indexed、verify_direct、ver.run、验收和状态推进 | 先观测实际 kernel 与 T。无草稿不等于绕过 Verifier |
| 35197–35836 | 拆 | emit_token、草稿更新、异步同步、检查及收尾 | 保留 EOS、取消、同步、异常和计数。先删草稿专用路径 |
| 35837–36246 | 留 | publish_done、延迟 token、检查点与计数 | 先输出最后 token，再结束。核对每次请求的 DONE 数量与字段 |
| 36247–36503 | 留 | 性能与专家统计、退出时会话保存、正常返回 | 36502 return 0。保留服务端的退出路径 |
| 36504–38838 | 候选 | 空行、独立生成、36743 prefill.run、38119 生成循环、清理 | 仅考虑删除 36505–38837，保留 38838 的函数右括号。先加非服务参数保护 |
| 38839–38901 | 候选 | Windows HIP 的线程栈入口包装 | CUDA 构建已排除。同步收窄 4190–4194，保留 CUDA main |

## 拆分时要守住的依赖

### 模型与计算

1. [启动器](../serve_qwen38.py#L124) 生成配置，[服务层](../terminal/serve/server.py#L4715) 还能改写参数。用实际进程启动日志核对最终 argv。只改启动器默认值并不能删掉运行时分支。
2. [CMake](../engine/CMakeLists.txt#L370) 将 session、expert_source、expert_cache、native_head、verify、mtp 和 dflash2 编进同一静态库。入口另链接 strata_prefill 和 strata_spec。删除调用、删除源文件、取消库链接是三件事。每步分别检查头文件、析构、符号引用与链接结果。
3. [专家源](../engine/src/core/expert_source.cpp) 提供 srcp，[专家缓存](../engine/src/core/expert_cache.cpp) 对应 xcache。13918 Drive 将请求接到 CPU 专家池。18328–18330 按 n_stages 选择回调和 user 指针。单卡取 drive_pool_multi 与 &drive，多卡才取 drive_pool_split 与 &split_drive。34908 还会选择 invariant 回调。函数与 user 必须成对变更。
4. [Prefill::run](../engine/src/prefill/prefill.cpp#L13629) 处理输入片段。缓存借出、补回、异步完成和前缀恢复都会影响下一轮。34925 按执行计划或 batch_direct_slot 决定 indexed，34930 调 run_slot_rows，34935–34936 另有树验证及 [Verifier::run](../engine/src/core/verify.cpp#L6666)。十几行日志无法区分所有分支。
5. `--spec 2` 是当前原生包能通过 6980 检查的最小窗口配置。不要把它和实际候选数混为一谈。禁用后缀、未装 MTP 的基线用 DONE 的两项草稿数验证。先保留窗口及验证器，后续另行评估更改接口。
6. [Python 进程封装](../terminal/serve/server.py#L979) 按 READY 协商能力。普通请求经过 GEN → T → DONE，错误走 ERR。21420 起的后台读线程处理 STOP 并设置 stop_req 和 g_prompt_stop_req。只保留单请求也不能换成只在请求间读取 stdin 的阻塞循环。21528 next_line 在 26803 和 34689 都有引用。

### 所有权与拆分顺序

| 生存期 | 现有锚点 | 边界 |
|---|---|---|
| 启动和进程 | Options、g、wt、native_dense、native_head、src、xcache、drive | 将纯参数处理与硬件探测分开。保持权重、设备缓冲区、回调对象的地址稳定 |
| 模型会话 | ss、KV、ver、sp、前缀与检查点 | 先确定 active_ss 和槽位绑定。多次请求复用，清理上下文后才可换会话 |
| 单条请求 | ids、q/r、p、window、outv、produced_n、cancelled | 提取输入解析和统计格式化，再迁移 Prefill 和 Decode。对象不能被脱离作用域的任务引用 |
| 异步工作 | StdinShared、adapt_thr、GPU 事件、后台写入 | 单独记录线程退出、事件等待和引用释放顺序。不要按文本顺序移动 RAII 守卫 |

先提取没有捕获的计算和输出格式化，再给现有闭包列读写集合，最后移动共享资源。不要一次性新增 Engine、Server 和 Runtime 三套包装。目标是让 main 只调度启动、服务循环与退出，减少实际维护的分支数。

## 建议的变更批次

| 先后 | 变更 | 合入前需要的证据 |
|---|---|---|
| 0 | 固定基线与测试输入 | 同一机器重建 trim，记录原始 token ID、启动参数、GGUF 哈希、环境开关和初始显存。此前生成结果只作参考 |
| 1 | 仅服务入口，移除独立生成 | 先保留早期查询和帮助，缺少 --serve 时在重型初始化前清晰报错。确认 36502 返回及 38838 闭合，审计尾段 session_release 和 cudaFree 的所有权。候选 2333 行约占全文 6.0% |
| 2 | 收窄 Windows CUDA 与单卡 | 清 HIP 包装，再剥离 stage、peer 和 split。禁止无意启用多设备。验证主卡权重完整、PLE 可读、PCIe 与 CPU 专家池仍工作 |
| 3 | 纯文本和无草稿 | 去掉图像命令、DF2 和 MTP 的独立入口，再检查模型头和链接。比较所有输出 ID、草稿数、单 token 和长输入 |
| 4 | 单活动请求 | 从协议入口关闭 BGEN 等命令，再解除所有 batch_step、pump、pipe_drain 调用。23821–26763 合计 2943 行是审计范围。先保留主会话 KV、前缀、取消与缓存借还 |
| 5 | 按生存期拆 main | 一次只移动一组职责。核对引用、GPU 同步和销毁次序。清理 CMake、帮助、Python 参数和不再可达的头文件放在最后 |

### 验证记录要求

- 在新工作树单独构建 Release、sm_89。以 [构建文件](../engine/CMakeLists.txt) 的 STRATA_ENABLE_CUDA 和 STRATA_BUILD_TESTS 开关启用测试。运行 CTest 和 API 测试。原先的 10 项主引擎测试不能证明 GPU 端到端正确。
- 同时核对 JSON 中 exe、cwd、pack、tokenizer、profile 和日志路径。原配置是绝对路径。权重与已有 pack 可以只读复用，不能误启动旧 exe。确认实际启动日志、可执行文件路径和构建提交一致。
- 覆盖启动查询、无效参数、空输入、单 token、短中文、982 token 样例、跨分块、近 32K、连续两轮、切换会话、生成中 STOP、取消后重试、EOF、显存不足和正常退出。检查跨请求不串内容、最后一个 token 不丢、终止原因正确。
- 固定温度 0、相同输入 ID、相同请求顺序与重启条件，比较完整输出 ID、首个分歧位置、prompt_read、reused、draft 数及结束原因。遇到差异先定位，不把速度相近当作正确性证明。
- 相同背景负载下交替运行基线 A 与候选 B，多轮 ABBA。分别记录预填充、生成、首 token 延迟、进程工作集、整卡峰值和启动前基线。记录异常值及两端提交。涉及量化数学的改动另做完整数值验证。

**证据范围**　区间和调用来自源码检查，运行证据仅来自旧版日志。未执行覆盖率采集。未将任何候选区间认定为经过验证的死代码。
