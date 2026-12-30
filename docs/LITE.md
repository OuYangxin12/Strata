# Lite 的真实请求路径

当前导读对应 Lite 单卡请求路径。从 [main](../engine/src/program/generate.cpp#L3564) 起读。之前的 [完整分区表](GENERATE_LITE.md) 保留旧版行号，适合与历史版本对照。

| 阅读顺序 | 对象和位置 | 带着什么问题读 |
|---|---|---|
| 1 | [Options](../engine/src/program/generate.cpp#L790) 和 [参数解析](../engine/src/program/generate.cpp#L3727) | 启动选项来自哪里？为什么 --serve 收到 GEN 才有真实提示词？ |
| 2 | [ModelGeometry](../engine/src/program/generate.cpp#L5317) | 编译时的形状怎样约束 GGUF 和执行器？ |
| 3 | [FileExpertSource](../engine/src/program/generate.cpp#L7924) → [ExpertCache](../engine/src/program/generate.cpp#L8411) → [Drive](../engine/src/program/generate.cpp#L9617) | 专家在哪里？缓存未命中时由谁获取？ |
| 4 | [服务作用域](../engine/src/program/generate.cpp#L11789) → [Verifier](../engine/src/program/generate.cpp#L12719) → [win_pool_fn](../engine/src/program/generate.cpp#L12960) | 单卡也用 drive_pool_multi。回调和传给它的对象必须匹配 |
| 5 | [adapt_tick](../engine/src/program/generate.cpp#L15365) 和 [StdinShared](../engine/src/program/generate.cpp#L15492) | 后台交换和 STOP 怎样跨越计算步骤？ |
| 6 | [READY](../engine/src/program/generate.cpp#L15933) → [请求循环](../engine/src/program/generate.cpp#L20493) → [GEN](../engine/src/program/generate.cpp#L20961) | 哪些变量由同一进程复用？哪些在下一条请求重建？ |
| 7 | [sp.run](../engine/src/program/generate.cpp#L24125) → [Prefill::run](../engine/src/prefill/prefill.cpp#L13629) | q 和 r 限定哪段输入？前缀复用和长输入分块为什么会改变执行路径？ |
| 8 | [Decode 循环](../engine/src/program/generate.cpp#L26753) → [ver.run](../engine/src/program/generate.cpp#L26526) → [Verifier::run](../engine/src/core/verify.cpp#L6666) | 为什么无 MTP 的请求也要调用验证器？ |
| 9 | [emit_token](../engine/src/program/generate.cpp#L26563) → [DONE](../engine/src/program/generate.cpp#L28038) → [统计](../engine/src/program/generate.cpp#L28436) | 怎样核对输出 ID、结束原因和耗时？ |

## 单卡执行

全部层在主 GPU 上执行。省略 `--layer-split` 或传 `--layer-split auto` 都使用这一布局，即使系统能看到多张卡。指定分层位置或传入非空 `--split-device` 会在模型加载前返回 2，包括同卡分段。旧配置中的 `--split-skip-if-fits` 和权重分段裁剪开关不再影响布局。

启动阶段删除分层规划后，入口从 32,494 行减至 30,721 行。请求阶段去掉跨卡传递和奇偶窗口流水线后，入口为 28,729 行。旧配置可以继续传 `--pipeline-windows`，正值会触发提示，执行时保持关闭。独立的辅助卡专家缓存和批处理仍保留。

- Prefill 从主卡专家缓存尾部借用空间，在验证窗口运行前归还。
- 普通解码和投机解码共用一个 Verifier。MTP 读取该验证器的输出，DFlash2 直接读取它保存的中间层数据。专家池的普通回调和窗口不变算术回调都接收同一个 Drive。
- 异步专家换入按批次复制。复制事件完成后才更新该批次的驻留表。CPU 测试 `lite_cache_test` 检查分批范围和借用槽数。实际复制顺序和输出仍需 GPU 回放验证。

## 草稿选择

[解码循环](../engine/src/program/generate.cpp#L26753) 每轮先选候选，再把窗口交给验证器。可以对照 [候选选择规则](../engine/include/strata/program/draft_selection.hpp) 和 [CPU 用例](../engine/tests/program/lite_draft_test.cpp) 阅读。

1. [延迟生成的 DFlash2 草稿](../engine/src/program/generate.cpp#L26765) 先看后缀能否接替本轮。命中时仍需保存已验证的上下文，未命中时从原位置继续生成。
2. [窗口宽度](../engine/src/program/generate.cpp#L26819) 由当前生成候选的模型决定。DFlash2 工作时，即使 MTP 已加载作备用，也不使用 MTP 上一轮的链长。
3. [后缀选择](../engine/src/program/generate.cpp#L26717) 区分确定性和采样。采样时使用请求开始时保存的策略，不用已抽出的首个 token 决定是否切换来源。
4. [树形候选](../engine/src/program/generate.cpp#L26910) 可以接入历史后缀。接入新节点可能改变旧节点的下标，因此每次都按 token 序列重新定位。选中的前缀若只有一条链且缓冲区足够，就交给连续窗口验证。

## Decode 窗口

从 [请求循环内的验证调用](../engine/src/program/generate.cpp#L27197) 看一次解码。普通解码的窗口只有一个输入 token。投机解码在它后面加候选，验证器一次给出每一行的预测。两种路径共用 [窗口规则](../engine/include/strata/program/decode_window.hpp)。

1. [组装候选](../engine/src/program/generate.cpp#L26943) 时，遇到语法边界就保留该 token，后面的候选等下一次掩码回复。
2. [选择有效行](../engine/src/program/generate.cpp#L27278) 时，连续候选必须与前一行的预测相同。树形候选沿匹配的子节点前进，保留原行号供状态提交使用。
3. [计算提交范围](../engine/src/program/generate.cpp#L27306) 后，[提交状态](../engine/src/program/generate.cpp#L27326)，再[发送输出](../engine/src/program/generate.cpp#L27422)。例如第一行预测命中、第二行预测未命中，就提交两行，输出命中的候选和第二行的预测。首轮合并提示词时只发送最后一行的预测。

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

## 后续裁剪边界

先在相同构建、相同内存模式下重复仓库题并定位首个分叉。下一处优先审计单卡的设备选择和切层预算。保留错误处理、CPU 专家池、内存守卫、实际计算内核与取消路径。不要按关键词删除 multi 或 slot。跨卡调用清理后再碰并发状态。每批记录提交、测试与回退点。
