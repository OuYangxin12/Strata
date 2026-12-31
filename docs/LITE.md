# 沿着一次请求读 Qwen3.8 Lite

从 [main](../engine/src/program/generate.cpp#L4192) 看进程入口，从 [run_lite_server](../engine/src/program/generate.cpp#L5915) 看启动顺序。只想了解一次文本推理，可以直接跳到 [服务循环](../engine/src/program/generate.cpp#L20004)。以下锚点对应 `786807dab`，代码变动后可搜索表中的符号。旧版对照见[首次裁剪地图](GENERATE_LITE.md)。

## 模型加载后，服务如何启动

[serve_loaded_model](../engine/src/program/generate.cpp#L6939) 在每次启动时执行一次。读这段时可以先看最后一行交给 [run_session](../engine/src/program/generate.cpp#L6971) 的参数，再回头看它们从哪里来。

1. [SessionResources](../engine/src/program/generate.cpp#L6901) 持有位置表、控制向量、[CUDA 流](../engine/src/program/generate.cpp#L6413)和[会话缓冲区](../engine/src/program/generate.cpp#L6465)。这些对象在整个服务循环内有效，退出时先停止读取，再释放流。
2. 设定验证器的提交方式，准备草稿词表。[专家排序](../engine/src/program/generate.cpp#L6532) 决定优先驻留哪些专家，后续由缓存使用。
3. [估算提示词缓冲区](../engine/src/program/generate.cpp#L6918) 后，把预算交给 [KV 容量规划](../engine/src/program/generate.cpp#L6926)。前者返回预算，后者把容量选择写回启动配置。
4. `run_session` 分配会话、建立专家缓存并绑定验证器。只看请求路径时，可以跳到[服务循环](../engine/src/program/generate.cpp#L20004)。[命令头](../engine/include/strata/program/request_options.hpp#L27) 给出槽位、生成预算和剩余字段的位置。批量请求先检查槽位，本轮只生成一个 token。随后[解析请求](../engine/src/program/generate.cpp#L6860)，再用提示词和请求选项[配置草稿模型](../engine/src/program/generate.cpp#L19966)。

## 先跟踪一条普通文本请求

假设进程已经输出 `READY`，收到 `GEN 2 11,12,13`。这里用三个示意 token 说明下标，假设没有前缀命中、草稿、批处理、合并窗口或提前停止。这个例子只说明控制流，未运行模型。

| 步骤 | 读哪里 | 此时的数据 |
|---|---|---|
| 接收 | [read_command](../engine/src/program/generate.cpp#L19630) → [解析调用](../engine/src/program/generate.cpp#L20052) → [parse_request_options](../engine/include/strata/program/request_options.hpp#L97) | `max_new=2`。遇到第一个没有等号的字段，解析器把 `11,12,13` 留给 token 列表解析。 |
| 恢复 | [resume](../engine/src/program/generate.cpp#L20367) → [已停放会话](../engine/src/program/generate.cpp#L20459) → [read_from](../engine/src/program/generate.cpp#L21656) | 本例从 0 开始。命中前缀时关注复用的长度，以及是否需要从头重读。 |
| 读提示词 | [prepare_segment](../engine/src/program/generate.cpp#L23585) → [分段循环](../engine/src/program/generate.cpp#L23615) | 先处理半开区间 `[0,2)`，即 11 和 12。短段可用 [read_windows](../engine/src/program/generate.cpp#L21714)，其他段走 [read_part](../engine/src/program/generate.cpp#L22233)，普通分块最终调用 [sp.run](../engine/src/program/generate.cpp#L22758) 和 [Prefill::run](../engine/src/prefill/prefill.cpp#L13629)。 |
| 进入解码 | [归还借用的槽位](../engine/src/program/generate.cpp#L23743) → [p 和 x](../engine/src/program/generate.cpp#L23786) | `p=2` 是下一个输入位置，`x=13` 是尚未提交的最后一个提示词 token。 |
| 验证 | [解码循环](../engine/src/program/generate.cpp#L25019) → [verify_window 调用](../engine/src/program/generate.cpp#L25316) → [实现](../engine/src/program/generate.cpp#L5517) → [Verifier::run](../engine/src/core/verify.cpp#L6666) | 这轮只有一行。验证器读入 13，把下一词预测写到 `outv[0]`。 |
| 提交并输出 | [计算范围](../engine/src/program/generate.cpp#L25422) → [commit_window](../engine/src/program/generate.cpp#L25443) → [emit_window](../engine/src/program/generate.cpp#L25539) | 提交输入 13 的状态，发出预测 token。随后 [更新 x 和 p](../engine/src/program/generate.cpp#L25743)，下一轮以刚输出的 token 为输入，位置变为 3。 |
| 收尾 | [publish_done](../engine/src/program/generate.cpp#L26143) → [请求统计](../engine/src/program/generate.cpp#L26525) | 第二个 token 发出后达到预算。服务返回 `DONE` 并继续等待命令。 |

这里最容易混淆的是 **已提交的输入** 和 **刚发出的预测**。例如第一轮输出 21 时，模型已经处理了 11、12、13。21 要等下一轮才作为输入写入模型状态。投机解码把一次推进的行数扩展到多行，仍遵守这个顺序。

## 模型如何进入服务

| 生命周期 | 入口和数据流 |
|---|---|
| 进程 | [main](../engine/src/program/generate.cpp#L4192) 先处理构建信息查询，然后设置 CUDA 环境。[parse_lite_options](../engine/src/program/generate.cpp#L3742) 返回退出码或 [Options](../engine/src/program/generate.cpp#L781)。推理要求 `--serve`。 |
| 模型 | [设备规划](../engine/src/program/generate.cpp#L5564) → [运行策略](../engine/src/program/generate.cpp#L5640) → [GGUF 元数据](../engine/src/program/generate.cpp#L5024) → [RoPE 配置](../engine/src/program/generate.cpp#L5079) → [加载权重](../engine/src/program/generate.cpp#L5214)。策略绑定、嵌入和投影对象由启动函数持有，直到 [serve_loaded_model](../engine/src/program/generate.cpp#L6939) 返回。 |
| 会话 | [FileExpertSource](../engine/src/program/generate.cpp#L8465) 提供专家数据，[ExpertCache](../engine/src/program/generate.cpp#L8952) 维护 GPU 驻留槽，[Drive](../engine/src/program/generate.cpp#L10158) 连接专家分发与 [Verifier](../engine/src/program/generate.cpp#L13237)。[win_pool_fn](../engine/src/program/generate.cpp#L13478) 中的 multi 指多行输入。 |
| 请求 | [输入线程共享状态](../engine/src/program/generate.cpp#L16006) → [READY](../engine/src/program/generate.cpp#L16436) → [服务循环](../engine/src/program/generate.cpp#L20004)。[SAVE 和 RESTORE](../engine/src/program/generate.cpp#L19717) 单独处理。每次生成重新建立 [RequestOptions](../engine/include/strata/program/request_options.hpp#L46)。 |
| 窗口 | [prepare_expert_cache](../engine/src/program/generate.cpp#L24761) 协调待完成拷贝和 [adapt_tick](../engine/src/program/generate.cpp#L15879)。RAM 热点替换分为[异步预取](../engine/src/program/generate.cpp#L5320)和[同步替换](../engine/src/program/generate.cpp#L5390)。[提交实现](../engine/src/program/generate.cpp#L5533) 区分连续输入、树路径和批处理槽。 |

首次阅读可以跳过会话存盘、批处理和草稿分支。排查取消时，从 [STOP 判定](../engine/src/program/generate.cpp#L25378) 看哪些结果在提交前被丢弃。排查批处理时，先看 `admit_batch` 如何保存总预算，再看 `batch_step` 如何推进已接入的槽。

## 单卡执行

全部层在主 GPU 上执行。省略 `--layer-split` 或传 `--layer-split auto` 都使用这一布局，即使系统能看到多张卡。指定分层位置或传入非空 `--split-device` 会在模型加载前返回 2，包括同卡分段。旧配置中的 `--split-skip-if-fits` 和权重分段裁剪开关不再影响布局。

Lite 不创建额外的层执行阶段。批处理由 [batch_step](../engine/src/program/generate.cpp#L18133) 推进。对外仍报告 `slot_read=0`，旧客户端传入的 `slot_read` 字段会被忽略。多阶段流水线探针已移除，设置 `STRATA_P4_TRACE` 不再生成空文件。辅助卡专家缓存仍可独立配置。

- Prefill 从主卡专家缓存尾部借用空间，在验证窗口运行前归还。
- 普通解码和投机解码共用一个 Verifier。MTP 读取该验证器的输出，DFlash2 直接读取它保存的中间层数据。专家池的普通回调和窗口不变算术回调都接收同一个 Drive。
- 异步专家换入按批次复制。复制事件完成后才更新该批次的驻留表。CPU 测试 `lite_cache_test` 检查分批范围和借用槽数。实际复制顺序和输出仍需 GPU 回放验证。

## 草稿选择

[解码循环](../engine/src/program/generate.cpp#L25019) 每轮先选候选，再把窗口交给验证器。可以对照 [候选选择规则](../engine/include/strata/program/draft_selection.hpp) 和 [CPU 用例](../engine/tests/program/lite_draft_test.cpp) 阅读。

1. [延迟生成的 DFlash2 草稿](../engine/src/program/generate.cpp#L25031) 先看后缀能否接替本轮。命中时仍需保存已验证的上下文，未命中时从原位置继续生成。
2. [窗口宽度](../engine/src/program/generate.cpp#L25085) 由当前生成候选的模型决定。DFlash2 工作时，即使 MTP 已加载作备用，也不使用 MTP 上一轮的链长。
3. [后缀选择](../engine/src/program/generate.cpp#L24983) 区分确定性和采样。采样时使用请求开始时保存的策略，不用已抽出的首个 token 决定是否切换来源。
4. [树形候选](../engine/src/program/generate.cpp#L25176) 可以接入历史后缀。接入新节点可能改变旧节点的下标，因此每次都按 token 序列重新定位。选中的前缀若只有一条链且缓冲区足够，就交给连续窗口验证。

## Decode 窗口

从 [请求循环内的验证调用](../engine/src/program/generate.cpp#L25316) 看一次解码。普通解码的窗口只有一个输入 token。投机解码在它后面加候选，验证器一次给出每一行的预测。两种路径共用 [窗口规则](../engine/include/strata/program/decode_window.hpp)。

1. [组装候选](../engine/src/program/generate.cpp#L25209) 时，遇到语法边界就保留该 token，后面的候选等下一次掩码回复。
2. [选择有效行](../engine/src/program/generate.cpp#L25394) 时，连续候选必须与前一行的预测相同。树形候选沿匹配的子节点前进，保留原行号供状态提交使用。
3. [计算提交范围](../engine/src/program/generate.cpp#L25422) 后，[提交状态](../engine/src/program/generate.cpp#L25443)，再[发送输出](../engine/src/program/generate.cpp#L25539)。例如第一行预测命中、第二行预测未命中，就提交两行，输出命中的候选和第二行的预测。首轮合并提示词时只发送最后一行的预测。

[CPU 用例](../engine/tests/program/lite_decode_test.cpp) 覆盖普通窗口、草稿不匹配、线性窗口过期、树形路径、掩码截断、EOS 和思考预算。GPU 端验证和提交仍需要模型回放。

## 历史工作记录（单卡裁剪前）

- 本地分支 lite/qwen38-4090d-9950x。原始 trim 的 38,901 行经过 [Phase 0 和 1](PHASE_01.md) 后有 36,295 行。03fa079aa 清掉非 CUDA 后端专属分支。1c79a1410 清理未编入 Flash Next 的其他模型分支和已经无引用的 logits_selection.hpp。当时为 32,494 行。保留 CUDA 构建下的操作系统适配，不保证其他构建组合可用。
- 用 Ninja 的 generate.cpp 编译参数执行 MSVC /EP。忽略空行和行首尾空白后，两个新版本和 Phase 1 都是 201,321 行，有效内容相同。最终 exe 与保留的 phase1.exe 同为 87,137,280 字节，二进制仅偏移 272、273、11008068、11008069 共四字节不同，两处都是同一时间戳变化。CTest 11/11。此阶段没有独立重跑完整 ABBA。
- 工作树 build/gpu 下保存 baseline.exe、phase1.exe、strata.exe。原配置里 exe 指向旧版，请用 build/lite.json 启动最终版。该配置共享原 pack 和原模型。build/phase01-results.zip 保存第一轮报告和样本。build/final.json 与 build/final.log 记录最终回放。
- 最终版从 [实测记录](PHASE_01.md) 的 fixed.json 派生 fixed256.json，把 --prefill 改为 256。使用以下命令复测。取消发生的时刻可能不同，测试跳过该条的 ID 比对，仍检查取消和重试行为。

```powershell
$env:STRATA_RESIDENT_PIN='0'
& ..\ds41-review\.venv\Scripts\python.exe engine/tests/program/qwen38_regression.py build/gpu/strata.exe build/fixed256.json build/final.json --deterministic --smoke --compare build/AS.json
```

五个请求均完成。取消及重试成功。四条长回答合计 2048 token，Decode 69.80 token/s。这是诊断配置，与默认 ABBA 分开。严格比较返回 1。算术和三个短提示一致，982 token 仓库题的输出下标 31 从 97794 变为 109865。此前 AS 和 BS 匹配。最终结果与另一组原版 AF1 完全匹配，但 AF1 的分块策略不同，不能代替同条件对照。

## 当前验证边界

[请求参数测试](../engine/tests/program/request_options_test.cpp) 覆盖文本与图片字段、未知键和跨请求隔离。[解码测试](../engine/tests/program/lite_decode_test.cpp) 包含索引槽位的容量边界。CPU 用例和主机编译不能验证 CUDA 内核、模型输出一致性或速度。上面的旧版回放记录只适用于对应版本。当前版本的模型回放应使用[回归入口](../engine/tests/program/qwen38_regression.py)，固定模型、分块和内存模式，再比较 token、取消与重试结果。
