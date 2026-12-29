<#
.SYNOPSIS
  Build strata-dsv41 natively on Windows 11 for RTX 4090D (sm_89) + Ryzen 9 9950X (AVX-512).
.DESCRIPTION
  Configures and builds Release/strata-dsv41.exe inside build-win11/.
  Pass -BuildTests to also compile and run host/IOCP/CUDA unit tests.
#>
[CmdletBinding()]
param(
  [switch]$BuildTests,
  [switch]$CpuOnly,
  [string]$BuildDir = "build-win11"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $RepoRoot

function Require-Tool([string]$Name, [string]$Hint) {
  if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
    throw "未找到命令 '$Name'。$Hint"
  }
}

Require-Tool "cmake" "请先安装 CMake >= 3.24（winget install Kitware.CMake）。"
if (-not $CpuOnly) {
  Require-Tool "nvcc" "请先安装 CUDA Toolkit 12.x/13.x 并确保 nvcc 在 PATH 中。"
}

# Check MSVC availability (vswhere)
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
  $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
  if (-not $vsPath) {
    Write-Warning "未检测到 MSVC C++ Build Tools，如果后续配置失败，请安装 Visual Studio 2022 生成工具（C++ 桌面开发工作负载）。"
  }
}

$cudaFlag = if ($CpuOnly) { "OFF" } else { "ON" }
$testFlag = if ($BuildTests) { "ON" } else { "OFF" }

Write-Host "==> Configuring strata-dsv41 (CUDA=$cudaFlag, arch=sm_89, tests=$testFlag)..." -ForegroundColor Cyan
$cmakeArgs = @(
  "-S", "engine",
  "-B", $BuildDir,
  "-A", "x64",
  "-DSTRATA_ENABLE_CUDA=$cudaFlag",
  "-DCMAKE_CUDA_ARCHITECTURES=89",
  "-DSTRATA_BUILD_TESTS=$testFlag"
)
cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure 失败。" }

Write-Host "==> Building Release..." -ForegroundColor Cyan
cmake --build $BuildDir --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "CMake build 失败。" }

if ($BuildTests) {
  Write-Host "==> Running CTest..." -ForegroundColor Cyan
  ctest --test-dir $BuildDir -C Release --output-on-failure
  if ($LASTEXITCODE -ne 0) { throw "CTest 存在失败用例。" }
}

if (-not $CpuOnly) {
  $exe = Join-Path $RepoRoot "$BuildDir\Release\strata-dsv41.exe"
  if (-not (Test-Path $exe)) {
    $exe = Join-Path $RepoRoot "$BuildDir\strata-dsv41.exe"
  }
  Write-Host ""
  Write-Host "编译完成: $exe" -ForegroundColor Green
  Write-Host "下一步安装 Python 依赖并启动 API 服务:" -ForegroundColor Cyan
  Write-Host "  pip install -r terminal\requirements.txt"
  Write-Host "  python serve_ds41.py --mock --port 8080                          # 无权重快速验证接口"
  Write-Host "  python serve_ds41.py --model D:\models\DeepSeek-V4.1-Flash.gguf  # 真模型启动"
} else {
  Write-Host "CPU 宿主库与测试构建完成 ($BuildDir)。" -ForegroundColor Green
}
