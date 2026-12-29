# Qwen3.8 Lite 第一次裁剪与回归记录

> 本文的源码行号对应 B 提交。后续版本请用 [最新入口地图](LITE.md)。

## 变更范围

- A 为 `51cdc12e26fe8018632333fee56b32da324af0fd`。新增固定输入和回归测试，generate.cpp 与原分支的 blob 相同。
- B 为 `2af940bc41d6b22773ee13de49ef67ce1a1b6a04`。只改动程序入口、构建测试注册和命令行测试。沿用 A 构建的底层库，重新编译 generate.cpp 并链接。两版都从本工作树构建。
- 入口从 38,901 行减至 36,295 行，删 2,628 行，增 22 行。主要移除原 36505–38837 的单次生成、命令行输入、一次性采样缓冲、logits 和分层输出文件等专用代码。保留服务退出路径和服务仍使用的路由统计。未修改 Core、CUDA 算子、采样数学或 Python API。
- 现在生成必须指定 `--serve`。旧 `--tokens`、`--tokens-file`、`--max-new` 返回 2。将输入改为 READY 后向 stdin 写 `GEN <max_new> <id,id,...>`。保留 --help、--version、--families、--geometry 和 --expert-support 等查询。未继续清理其他模式和所有遗留字段。
- A 的 CTest 通过 10/10，B 通过 11/11。新增的 [lite_serve_cli](../engine/tests/program/lite_serve_cli.cmake) 核对退出码和诊断。它不加载模型。下述实测直接执行二进制，不经过 HTTP。

### 更新后的入口行号

[main](../engine/src/program/generate.cpp#L4142) → [参数检查](../engine/src/program/generate.cpp#L4864) → [服务作用域](../engine/src/program/generate.cpp#L16317) → [READY](../engine/src/program/generate.cpp#L21753) → [请求循环](../engine/src/program/generate.cpp#L26492) → [GEN](../engine/src/program/generate.cpp#L26973) → [Prefill](../engine/src/program/generate.cpp#L30547) → [Decode](../engine/src/program/generate.cpp#L33932) → [普通验证路径](../engine/src/program/generate.cpp#L34664) → [输出](../engine/src/program/generate.cpp#L34925) → [DONE](../engine/src/program/generate.cpp#L35577)。其他分支仍可能走不同调用点。

## 实验条件

Windows x64，RTX 4090 D 24 GiB，Ryzen 9 9950X，系统可见约 61.7 GiB，驱动 610.88，MSVC 19.51，CUDA 13.3.33，Ninja Release sm_89。模型为 ISTA-DASLab Qwen3.8-Flash-Next GSQ-RCO IQ2_XS。沿用先前下载并校验的两片 GGUF、同一 pack 和 profile。

两版 exe 的 SHA-256 如下。二进制含构建信息，独立重编不要求文件哈希相同。

| 版本 | 字节 | SHA-256 |
|---|---:|---|
| A | 87341056 | `A8A9EA45C0F4A019A780127EC3D72D5CCAED1176E153A6F11A429EB7DB702FF8` |
| B | 87137280 | `AEA17C4615A131EB54A2B68F5FC6E735053E04F9683E38517B52DA92D720CC07` |

## 本机复测

在 x64 MSVC 开发环境中，使用同一工作树分别检出 A、B 时执行以下构建步骤。先保存 A 为 baseline.exe，再构建 B。当前本地已有两份产物，无需再次切换提交即可回放。编译用的 TEMP、TMP 均指向工作树下的 build/tmp。

```powershell
$env:CUDA_PATH = (Resolve-Path ../cuda-13.3).Path
$env:Path = "$env:CUDA_PATH\bin;$env:CUDA_PATH\bin\x64;$env:CUDA_PATH\nvvm\bin;$env:Path"
cmake -G Ninja -S engine -B build/gpu -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=89 -DSTRATA_ENABLE_CUDA=ON -DSTRATA_BUILD_TESTS=ON
cmake --build build/gpu --parallel 8
ctest --test-dir build/gpu --output-on-failure
```

[回放测试](../engine/tests/program/qwen38_regression.py) 只读取配置的 args，exe 由命令行明确指定。输入见 [固定样本](../engine/tests/program/qwen38_cases.json)。命令等价于本机采样时逐次调用的测试，不含外部资源采样器。首次 A1 与 B1 之间编译了 B，之后所有测量均逐个进程顺序运行。

```powershell
$py = '..\ds41-review\.venv\Scripts\python.exe'
$test = 'engine/tests/program/qwen38_regression.py'
$cfg = '../qwen38-review/strata-qwen38.json'
foreach ($tag in 'A1','B1','B2','A2','A3','B3','B4','A4') {
    $exe = if ($tag.StartsWith('A')) { 'build/gpu/baseline.exe' } else { 'build/gpu/strata.exe' }
    & $py $test $exe $cfg "build/replay-$tag.json"
    if ($LASTEXITCODE) { throw $tag }
    Start-Sleep -Seconds 3
}
```

参数为 `--serve --pack <pack> --native <shard1> --ple-gguf <shard2> --expert-profile <profile> --expert-cache auto --prefill auto --spec 2 --spec-min-p 0.5 --max-context 32768 --kv int8 --resident-experts --vram-reserve-mib 1536 --suffix-draft 0`。每个进程先用 28 token 算术题预热，随后按固定顺序发送 26、27、27、982 token 的中文请求，各生成 512 token。温度为 0。算术题不计入速度。另用 --deterministic --smoke 跑相同样本、异步 STOP 和再次问答。

## 两轮 ABBA 实测

单位为 token/s、毫秒及 MiB。Prefill 和 Decode 分别用每轮四个请求的实际读取或生成 token 总数除以对应的 DONE 时间总和，之后对各轮取算术均值。单列 982 token 的 Prefill 便于区分短请求固定开销。首 token 是三个短请求从写入 GEN 到读出第一个 T 的平均墙钟时间。资源来自进程外 nvidia-smi 与 psutil 约每 0.7 秒采样的全程峰值，可能漏掉瞬时尖峰。整卡和全机数字包含其他程序，RSS 为引擎工作集。

| 顺序 | GPU 专家数 | 主机专家 | Prefill | 982 Prefill | Decode | 首 token | 整卡 | 全机 | RSS |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| A1 | 12039 | 锁页 | 943.16 | 2038.61 | 111.77 | 223.54 | 22989 | 53618 | 32588 |
| B1 | 11981 | 锁页 | 962.39 | 2030.18 | 111.36 | 215.66 | 22950 | 52976 | 32667 |
| B2 | 12093 | 锁页 | 1026.68 | 2100.98 | 113.03 | 197.76 | 23293 | 52797 | 32511 |
| A2 | 12093 | 锁页 | 1022.04 | 2024.32 | 112.71 | 193.53 | 23312 | 53044 | 32512 |
| A3 | 11938 | 锁页 | 1029.07 | 2023.91 | 111.16 | 190.89 | 23334 | 52823 | 32727 |
| B3 | 12093 | 可分页 | 569.44 | 758.77 | 106.90 | 198.90 | 23102 | 52168 | 32015 |
| B4 | 12089 | 锁页 | 940.66 | 1900.89 | 109.70 | 213.39 | 23336 | 53207 | 32516 |
| A4 | 11883 | 锁页 | 973.87 | 2022.24 | 111.67 | 210.25 | 22690 | 53038 | 32802 |

| 汇总 | A | B | B 相对 A |
|---|---:|---:|---:|
| 全部 Prefill | 992.03 | 874.79 | −11.82% |
| 982 Prefill | 2027.27 | 1697.71 | −16.26% |
| Decode | 111.83 | 110.25 | −1.41% |
| 短请求首 token（ms） | 204.55 | 206.43 | +0.92% |
| 整卡峰值均值（MiB） | 23081 | 23170 | +0.39% |
| 全机峰值均值（MiB） | 53131 | 52787 | −0.65% |
| 引擎 RSS 峰值均值（MiB） | 32657 | 32427 | −0.70% |

**异常与限制**　B3 的日志记录了 29.18 GiB 锁页申请失败，回退到可分页内存，982 token 预填充用时 1294.2 ms。无法凭一次回退判定成因，也不能断言裁剪没有性能影响。作为敏感性分析，只看锁页成功样本（A 四次、B 三次，非平衡比较），Prefill 为 992.03 与 976.58，Decode 为 111.83 与 111.36。完整第一轮 ABBA 都锁页成功，Prefill 为 982.60 与 994.54，Decode 为 112.24 与 112.20。这里没有证明提速。此前 API 单次测试的后台占用和测量路径不同，不作为 A。

## 输出比较

固定输入、温度 0 并不能保证自动配置下逐 token 重现。算术预热答案均为 391。四组同编号 A/B 的长回答均达到 512 token，以下为第一处不同的输出 ID 下标，从 0 开始。A1 对 A2 也有差异。差异并非裁剪版独有，不能据此断言两版数值等价。

| 比较 | 天空 | 光合作用 | 水循环 | 仓库 |
|---|---:|---:|---:|---:|
| A1 / B1 | 23 | 135 | 240 | 405 |
| A2 / B2 | 23 | 14 | 5 | 2 |
| A3 / B3 | 24 | 14 | 164 | 2 |
| A4 / B4 | 45 | 14 | 227 | 33 |
| A1 / A2 | 23 | 14 | 5 | 2 |
| Acheck / Bcheck，仅增加 --deterministic 和取消测试 | 197 | 135 | 相同 | 31 |

Acheck 和 Bcheck 均在 8 个 token 后收到 cancel，重试成功。两次确定性测试仍然启用了自动缓存容量和自适应交换。固定条件另测如下。

### 固定配置的输出回归

在程序目录中生成 build/fixed.json，复用相同权重和内容相同的 expert-profile.bin，配置只读 args。把 --expert-cache 从 auto 改为 9000，添加 --adapt-every 100000 和 --adapt-swaps 0。引擎按实际专家大小分配了 9454 个 GPU 槽，日志确认 adaptive swaps off。以下都带 --deterministic --smoke，专门用于定位差异，不并入默认速度统计。

| 回放顺序 | 内存 | Prefill | Decode | 输出比较 |
|---|---|---:|---:|---|
| AF1 | 自动锁页失败，回退 | 412.30 | 66.56 | 第一对参照 |
| BF1 | 自动锁页失败，回退 | 417.57 | 66.93 | 第一对五个请求完全一致 |
| BF2 | 锁页成功 | 478.68 | 38.73 | 第二对候选 |
| AF2 | 锁页成功 | 486.84 | 39.15 | 第二对仅仓库题下标 2 起不同 |

以上两对均正确取消，重试答案一致。异步 STOP 在收到第 8 个 token 时发送，实际结束前可能多收到 token。测试只断言取消原因及重试，不把被取消请求的长度当作严格基准。锁页与可分页之间的差异不能证明由内存本身引起，启动时的资源预算和执行计划也可能影响结果。

以下命令将测试的内存模式固定为可分页。保留产线配置的自动选择，不把该开关设成系统默认。

```powershell
$c = Get-Content $cfg -Raw | ConvertFrom-Json
$c.args[$c.args.IndexOf('--expert-cache')+1] = '9000'
$c.args[$c.args.IndexOf('--expert-profile')+1] = "$PWD\terminal\data\expert-profile.bin"
$c.args += @('--adapt-every','100000','--adapt-swaps','0')
$c | ConvertTo-Json -Depth 8 | Set-Content build/fixed.json -Encoding utf8NoBOM
$old = $env:STRATA_RESIDENT_PIN
try {
    $env:STRATA_RESIDENT_PIN = '0'
    & $py $test build/gpu/baseline.exe build/fixed.json build/replay-AP.json --deterministic --smoke
    if ($LASTEXITCODE) { throw 'baseline failed' }
    & $py $test build/gpu/strata.exe build/fixed.json build/replay-BP.json --deterministic --smoke --compare build/replay-AP.json
    if ($LASTEXITCODE) { throw 'candidate or output comparison failed' }
} finally {
    $env:STRATA_RESIDENT_PIN = $old
}
```

显式禁用锁页的 AP / BP 预填充为 534.66 / 518.63，生成为 66.56 / 66.53。仓库题下标 2 起不同，以上 --compare 会报告该次分歧。继续把 --prefill auto 改为 --prefill 256，其余保持与 AP/BP 相同，得到 AS / BS。预填充为 558.98 / 581.60，生成 68.32 / 68.61。五个请求共 2052 个输出 ID 及结束原因全部一致，取消后重试也一致。两版各只测一次该设置，不能推断固定分块必然消除差异。该配置只用于回归，不作为默认提速方案。

B 经 Python 服务实测 /health 已加载，/v1/chat/completions 返回 200，17 × 23 回答 391。服务测试结束后已停止。

## 继续工作

- 本地 build/phase01-results.zip 保存原始管道结果、资源采样、服务日志、配置与汇总表。build/gpu/baseline.exe 为 A，build/gpu/strata.exe 为 B。构建下一版前保留 B 副本。模型和 pack 由相邻目录共享，切勿覆盖或清理。
- 本轮没有验证近 32K、长时稳定性、全量 API 或完整数值套件。默认配置不满足严格逐 token 等价。将 AS/BS 配置用作后续对照，同时保留正常配置的性能测试。若输出不稳定，先查原版重复性，避免把噪声当作通过。
- 下一阶段优先处理不参与 Windows CUDA 编译的其他后端源码，检查预处理结果与重编产物。避免再次改动模型计算路径，逐批提交。继续期间按用户要求检查 5 小时额度，低于 10% 时保存进度并安排重置后继续。
