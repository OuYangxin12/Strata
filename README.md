# Strata（Qwen3.8-Flash-Next × RTX 4090D + Ryzen 9 9950X 定制裁切分支）

> 当前为 `lite/qwen38-4090d-9950x`。先看 [Lite 入口导读](docs/LITE.md) 和 [实测记录](docs/PHASE_01.md)。下文是 trim 的原始说明。Lite 请留在本分支构建，生成使用 `--serve`。

本分支（`trim/qwen38-4090d-9950x`）基于你的 Fork [`OuYangxin12/Strata`](https://github.com/OuYangxin12/Strata)（`main` 基线提交 `b931c30`，保持未改动）定向裁切而来，与另一条学习用分支 [`trim/ds41-4090d-9950x`](https://github.com/OuYangxin12/Strata/tree/trim/ds41-4090d-9950x) 互不干扰。

专为以下单一目标环境打造：

- **模型**：**Qwen3.8-Flash-Next**（主引擎 `strata` + 零 `llama.cpp` 自研视觉编码器 `strata-vision` + 自动 pack 工具）
- **硬件**：**NVIDIA RTX 4090D（Ada Lovelace, `sm_89`, 24 GB VRAM）+ AMD Ryzen 9 9950X（16 核原生 AVX-512）+ 64 GB DDR5 + NVMe SSD**
- **服务层**：保留精简版 **Python API 服务**（OpenAI `/v1/chat/completions`、`/v1/responses`、Anthropic `/v1/messages`、工具调用、图片理解、`/health`、`/v1/telemetry`）

---

## 一、为什么 Qwen3.8-Flash-Next 更适合你的 64 GB 内存

| 量化版本 | 下载体积 | 常驻 RAM 专家 | 64 GB 内存体验 | 推荐度 |
| :--- | ---: | ---: | :--- | :--- |
| **`IQ2_XS`** | ~68 GB（+ ~6 GB MTP） | ~35.5 GB | **极稳极快**：全部专家常驻 RAM + 热专家进 24 GB 显存，零 SSD 专家溢出 | **首选推荐** |
| **`Q2_0`** | ~66 GB（+ ~6 GB MTP） | ~34.0 GB | 最快，略省内存 | 追求极限速度 |
| **`IQ3_XXS`** | ~76 GB（+ ~6 GB MTP） | ~43.0 GB | 质量更好；128K 上下文建议少开占内存应用 | 追求质量 |
| **`IQ3_S`** | ~84 GB（+ ~6 GB MTP） | ~50.0 GB | 64 GB 较满，仅建议轻负载使用 | 谨慎选择 |
| **Coder `IQ1_M`** | 29.6 GB 分片 1 | ~23.0 GB | 仅保留编程半数专家，中文弱于全量版 | 纯写代码可选 |

> 相比 DS41（最小 `IQ1_S` 96.71 GiB + Engram 103 GiB），Qwen3.8 全系专家都能完整驻留 **64 GB DDR5**，无需把冷专家溢出到 SSD；而且与仓库里的 `HOW_IT_WORKS`、`DETAILS` 与论文 100% 对应。

---

## 二、Windows 11 原生 vs WSL2

**推荐原生 Windows 11**（`build_win11_4090d.ps1` 为主入口，`build_wsl2_4090d.sh` 作备选）：

- 直接调度完整 **64 GB 物理内存**（WSL2 默认限额一半内存且双层页缓存竞争）
- 直通 NVMe 异步读取 29 GB 第二分片（PLE 查找表，`direct_file.cpp`），避免 WSL2 经 `/mnt/d` 9P 协议劣化
- WSL2 的 CUDA 依然经 Windows WDDM `/dev/dxg` 转发，没有额外性能优势

---

## 三、裁切清单（10,409 → 874 个文件，精简约 91.6%）

- **保留**：
  - `engine/`：`strata`、`strata_engine`、`strata_prefill`、`strata_pf_own`、`strata_pf_fp4`（`sm_89` 桩）、`strata_kernels`、`strata_core`、`strata_spec`、`strata_kernels_cpu`（AVX/AVX2/AVX-512）、`strata_quant`（零 `ggml` 库依赖）与 10 个零 `ggml` 宿主 CPU 单测
  - `engine/third_party/{ggml,stb}/`：仅保留 `ggml-common.h` / `ggml-common-tq.h` 与 `stb_image.h` 极小纯头文件
  - `engine/cmake/strata-utf8.manifest`（中文/UTF-8 路径兼容）
  - `terminal/tools/vision/`：自研 cleanroom `strata-vision`（AVX-512 + 可选 CUDA `sm_89`，零 `llama.cpp` / `mtmd`）
  - `terminal/serve/`、`terminal/strata_control/`、精简 `terminal/strata_cli/{__init__.py,client.py}`（`server.py` 在无 `web/` 目录时对 `/` 返回 JSON 404）
  - `terminal/tools/`：`iq_pack.py`、`mtp_rt.py`、`draft_vocab.py`、`make_profile.py`、`pack_index.py`、`strata_tokenizer.py`、`strata_gguf*.py`、`strata_quants.py`、`strata_quant_tables.py`、`gguf_reader.py`、`gguf_writer.py` 等必需工具
  - `terminal/data/`：`expert-profile.bin`、`expert-profile-coder.bin`、`draft_vocab.bin`、`draft_vocab_en.bin`、`gguf_fingerprints.json`、`settings-register.json`
  - 新增：`engine/CMakeLists.txt`（单入口锁定 `sm_89` + `CMAKE_CUDA_STANDARD 20` + `-Xcompiler=/utf-8`）、`terminal/tools/vision/CMakeLists.txt`、`build_win11_4090d.ps1`、`build_wsl2_4090d.sh`、`serve_qwen38.py`
- **已移除**：`app/`（桌面端）、`terminal/serve/web/`（Web UI 与 KaTeX 静态资源，纯 API 模式）、`docs/`、`tools/`、`engine/src/{dsv41,qwen35,q4lite,hy4flash*,inkling2,ling32,nemochonk,glimmer,image,split,mgpu,tp,bridge}/`、`engine/{metal,sycl,spark}/`、`engine/third_party/{strata-ggml,strata-gguf-py,zstd-dec}/`、HIP/Metal/SYCL/ARM 后端与 ~200 个无关测试。

---

## 四、Windows 11 原生快速上手（3 步）

### 前置依赖
- Visual Studio 2022（「使用 C++ 的桌面开发」）
- CUDA Toolkit 12.x 或 13.x（`nvcc` 在 `PATH` 中）
- CMake ≥ 3.24、Python 3.10+（推荐 3.12）

### 1. 拉取分支并编译 `strata.exe` 与 `strata-vision.exe`
```powershell
git fetch origin
git checkout trim/qwen38-4090d-9950x
.\build_win11_4090d.ps1 -BuildTests
```
*(产物位于 `build-win11\Release\strata.exe` 与 `build-win11-vision\Release\strata-vision.exe`；跳过视觉加 `-NoVision`。)*

### 2. 安装精简 Python 依赖并无权重冒烟
```powershell
pip install -r terminal\requirements.txt
python serve_qwen38.py --mock --port 8080
```

### 3. 启动真模型（首次自动调用 `iq_pack.py` 生成原生 pack 与 tokenizer）
```powershell
python serve_qwen38.py `
  --model D:\models\Qwen3.8-Flash-Next-IQ2_XS-00001-of-00002.gguf `
  --mtp D:\models\mtp\rt `
  --mmproj D:\models\mmproj-Qwen3.8-Flash-Next-BF16.gguf `
  --max-context 131072 `
  --kv int8 `
  --port 8080
```
*(加 `--dry-run` 可预览生成的 `strata-qwen38.json` 与命令；若 MTP 还是 GGUF 文件，用 `--mtp-gguf D:\models\mtp-q2_0.gguf` 可自动转换。)*

> **WSL2 / Linux 备选构建**：`./build_wsl2_4090d.sh`（产物在 `build-wsl2/strata` 与 `build-wsl2-vision/strata-vision`）。

---

## 五、已验证与待实机验证范围

- **✅ 已在远端纯 CPU Linux VM 验证**：
  - C++ / CUDA / Vision 头文件依赖闭合审计：0 缺失（engine 651 个文件、vision 37 个文件）
  - 主引擎宿主库编译（`STRATA_ENABLE_CUDA=OFF`，零 `ggml`）：`libstrata_quant.a`、`libstrata_spec.a`、`libstrata_kernels_cpu.a`（AVX/AVX2/AVX-512）及 **10/10** CPU 单测通过（`0.74s`）
  - 自研 `strata-vision` CPU 编译（零 `llama.cpp` / `mtmd`）：**3/3** 单测通过（`1.40s`）
  - Python 语法与导入审计：全量 `py_compile` 通过，`ALL_IMPORTS_OK`
  - 7 份 Qwen3.8 / 核心 API 测试集：初跑 598 passed / 1 skipped / 2 failed（仅因裁剪 `web/`），修补纯 API 模式 `/` 返回 JSON 404 后复跑 `WebApp` **13 passed / 1 skipped / 0 failed**（合计 **599 passed, 2 skipped, 0 failed, 5,688 subtests passed**）
  - `serve_qwen38.py --dry-run` 配置生成正确，实时 `--mock` HTTP 接口验证 `/health`、`/v1/telemetry`、`/v1/chat/completions`、`/v1/messages` 均为 **HTTP 200**，`/` 返回 JSON **404**
- **⚠️ 需在你的 Windows 11 + RTX 4090D 实机验证**：
  - `nvcc` CUDA `sm_89` 编译与 cuBLAS/cuBLASLt 链接（`strata.exe`、`strata-vision.exe`）
  - 真实 Qwen3.8-Flash-Next 分片（`IQ2_XS` / `IQ3_XXS`）与 MTP / Vision 推理
