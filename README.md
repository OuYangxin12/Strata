# Strata（DS41 × RTX 4090D + Ryzen 9 9950X 定制裁切分支）

本分支（`trim/ds41-4090d-9950x`）基于你的 Fork [`OuYangxin12/Strata`](https://github.com/OuYangxin12/Strata)（`main` 基线提交 `b931c30`，保持未改动）定向裁切而来，专为以下单一目标环境打造：

- **模型**：**DeepSeek-V4.1-Flash-1214**（`strata-dsv41`，100% cleanroom，零 `ggml` / `llama.cpp` 依赖）
- **硬件**：**NVIDIA RTX 4090D（Ada Lovelace, `sm_89`, 24 GB VRAM）+ AMD Ryzen 9 9950X（16 核原生 AVX-512）+ 64 GB DDR5 + NVMe SSD**
- **服务层**：保留精简版 **Python API 服务**（兼容 OpenAI `/v1/chat/completions`、`/v1/responses`、Anthropic `/v1/messages`、DSML 工具调用、Vision 与 `/health` / `/v1/telemetry`）

---

## 一、Windows 11 原生 vs WSL2 选型结论

**结论：强烈推荐直接使用原生 Windows 11，WSL2 仅作备选。**

基于本仓库真实源码的三点工程依据：

1. **Engram NVMe I/O 在 Windows 上有专属深度优化**：查看 [`engine/src/dsv41/ds4_engram_io.hpp`](engine/src/dsv41/ds4_engram_io.hpp)，Windows 分支专门实现了基于 **IOCP + `FILE_FLAG_OVERLAPPED`（高达 128 深度并行队列）的无缓冲 NVMe 批量异步读取**，直接吃满 PCIe NVMe 带宽；WSL2 若把模型放在 Windows 盘（`/mnt/d/...`），经 9P 协议虚拟化会出现严重延迟劣化，即便放在 VHDX 里也多了一层虚拟块设备开销。
2. **完整的 64 GB 系统内存可用**：DS41 主体量化文件（如 `IQ1_S` 96.71 GiB）需要尽可能多的系统 RAM 做专家驻留与页缓存，原生 Windows 11 直接调度全部物理内存；WSL2 默认有 VM 内存上限且存在宿主机/虚拟机双层页缓存竞争。
3. **WSL2 的 GPU 并不比原生更快**：WSL2 通过 `/dev/dxg` 走 Windows WDDM 驱动转发 CUDA 调用，并不能绕过 WDDM 切换成本，反而多了一层虚拟机边界。

> **什么时候选 WSL2？** 仅当你特别想用 GCC/Linux 调试工具（或跑纯 Linux 侧 CI/脚本）时使用本仓库附带的 `./build_wsl2_4090d.sh`。若在 WSL2 跑真模型，务必将模型放在 WSL2 原生 ext4 文件系统（而非 `/mnt/c`），并在 `%UserProfile%\.wslconfig` 中提高 `memory=` 上限（如 `48GB`）。

---

## 二、裁切成果清单

全仓库从 **10,409 个文件** 精简至 **268 个核心文件**（砍掉约 **97.4%** 无关代码）：

- **保留**：
  - `engine/src/dsv41/`（移除 `hip/`、`metal/`、`sycl/`、`ds4_os_apple.h`、`ds4_iq_hip_r/s.inc`、`dsv41_multivendor.cmake` 与旧 `CMakeLists.txt`；保留 `ds4_iq_hip.inc` 仅用于满足 `ds4_iq.cu` 内部受 `#if defined(STRATA_USE_HIP)` 保护的 `#include`）
  - `engine/src/quant/`（仅保留 x86-64 AVX/AVX2/AVX-512，移除 `arm/`）
  - `engine/src/platform/io_priority.cpp` 及 18 个 DS41 精确依赖头文件
  - `engine/tests/dsv41/`（保留 `ds4_q10_test.cpp`、`ds4_mv_arch_test.cpp`、`ds4_engram_overlapped_test.cpp`、`ds4_q10_cuda_test.cu`）
  - `engine/cmake/strata-utf8.manifest`（确保 Windows 11 下中文/UTF-8 模型路径正常打开）
  - `terminal/serve/`（64 个传递依赖 `.py` 模块 + `chat_template.jinja` + `fixtures/deepseek41/chat_template.jinja` + DS41 测试 `test_dsv41_1214.py` / `test_dsv41_parallel.py`）
  - `terminal/strata_control/`（85 个精确传递依赖 `.py` 模块 + `update_keys.json`）
  - `terminal/tools/`（按需保留 `strata_tokenizer.py`、`gguf_reader.py` 以满足 `PromptEncoder`、GGUF/HF tokenizer 提取与 `gguf_preflight.py` 依赖）
  - `terminal/strata_cli/`（按需保留 `__init__.py`、`client.py` 以满足 `/v1/telemetry` 端点所需的 `normalize_legacy`）
  - 新增：`engine/CMakeLists.txt`（单入口锁定 `sm_89`、`CMAKE_CUDA_STANDARD 20` 与 MSVC `-Xcompiler=/utf-8`）、`build_win11_4090d.ps1`、`build_wsl2_4090d.sh`、`serve_ds41.py`
- **已完全移除**：`app/`（Tauri + Node/React 桌面端）、`docs/`、`tools/`、`engine/metal/`、`engine/sycl/`、`engine/spark/`、`engine/third_party/`、所有其他模型家族（Qwen/NemoChonk/Inkling/Ling/Hy4/Glimmer）、`terminal/strata_cli/` 其余 CLI 子命令、`terminal/tools/` 其余工具脚本、`terminal/serve/web/`、`ggml`/`llama.cpp` 相关内容。

---

## 三、RTX 4090D (24 GB) + 9950X + 64 GB DDR5 推荐模型组合

针对你的显存（24 GB）、内存（64 GB）与 Zen 5 AVX-512 配置，建议首选 **ISTA-DASLab GSQ-RCO** 版本：

- **主模型**：`DeepSeek-V4.1-Flash-1214 IQ1_S`（1.50 bpw，约 96.71 GiB）— 24 GB 显存作为热专家池 + 64 GB 内存承载剩余热专家 + NVMe 流式溢出
- **Engram 查找表**：`IQ4_NL GGUF`（约 103.0 GiB）— 放在最快 PCIe 4.0/5.0 NVMe SSD 上，由 Windows IOCP 批量异步预读
- **推测解码草稿器**：`DSpark-3 MoE drafter`（约 7.92 GiB，默认自适应开启）
- **视觉编码器（可选）**：`mmproj-Q8_0`（0.48 GiB），24 GB 显存默认启用 `--vision-mode gpu`

---

## 四、Windows 11 原生快速上手（3 步）

### 前置依赖
- Visual Studio 2022（含「使用 C++ 的桌面开发」工作负载）
- CUDA Toolkit 12.x 或 13.x（确保 `nvcc` 在 `PATH` 中）
- CMake ≥ 3.24、Python 3.10+（推荐 3.12）

### 1. 拉取裁切分支并编译 `strata-dsv41.exe`
```powershell
git fetch origin
git checkout trim/ds41-4090d-9950x
.\build_win11_4090d.ps1
```
*(如需同时编译并运行宿主/IOCP/CUDA 单测，加 `-BuildTests`。)*

编译产物：`build-win11\Release\strata-dsv41.exe`（仅包含 `sm_89`，编译速度极快）。

### 2. 安装精简 Python 依赖并先做无权重接口测试
```powershell
pip install -r terminal\requirements.txt
python serve_ds41.py --mock --port 8080
```
另开终端验证：
```powershell
curl http://127.0.0.1:8080/health
curl http://127.0.0.1:8080/v1/chat/completions -H "Content-Type: application/json" -d '{"model":"deepseek-v4.1-flash-1214","messages":[{"role":"user","content":"你好"}]}'
```

### 3. 启动真模型 API 服务
```powershell
python serve_ds41.py `
  --model D:\models\DeepSeek-V4.1-Flash-1214-IQ1_S.gguf `
  --engram D:\models\engram-IQ4_NL.gguf `
  --dspark D:\models\dspark-3.gguf `
  --mmproj D:\models\mmproj-Q8_0.gguf `
  --vision-mode gpu `
  --host 127.0.0.1 --port 8080
```
*(先加 `--dry-run` 可预览生成的 `strata-dsv41.json` 与启动命令。)*

> **WSL2 / Linux 备选构建**：`./build_wsl2_4090d.sh`（产物在 `build-wsl2/strata-dsv41`）。

---

## 五、已验证与待实机验证范围

- **✅ 已在远端 Linux VM 验证**：
  - 全量 C++ / CUDA / `.cuh` / `.inc` 头文件依赖闭合审计（0 缺失）
  - `engine/CMakeLists.txt` 宿主库编译（`STRATA_ENABLE_CUDA=OFF`：`strata_quant` + `strata_dsv41_host` + `ds4_q10_test` + `ds4_mv_arch_test` CTest 通过）
  - Python 语法检查、传递导入闭合、DS41 单测（`test_dsv41_1214.py`、`test_dsv41_parallel.py` 13/13 通过）以及 `serve_ds41.py --mock` 实时 HTTP 验证（`/health`、`/v1/telemetry`、OpenAI `/v1/chat/completions`、Anthropic `/v1/messages` 均为 HTTP 200）
- **⚠️ 需在你的 Windows 11 + RTX 4090D 实机验证**：
  - `nvcc` CUDA `sm_89` 编译与链接（远端 VM 无 NVIDIA GPU / CUDA Toolkit）
  - `ds4_q10_cuda_test.exe` CUDA 测试、`ds4_engram_overlapped_test.exe` Windows IOCP 测试与真实 DS41 模型权重加载推理
