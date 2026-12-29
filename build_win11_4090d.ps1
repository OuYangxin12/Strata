<#
.SYNOPSIS
  Build Qwen3.8-Flash-Next (strata.exe + strata-vision.exe) natively on Windows 11
  for RTX 4090D (sm_89, 24 GB) + Ryzen 9 9950X (AVX-512).
.DESCRIPTION
  Configures and builds:
    - build-win11\Release\strata.exe
    - build-win11-vision\Release\strata-vision.exe  (unless -NoVision)
  Pass -BuildTests to compile and run zero-ggml host CPU & Vision unit tests.
#>
[CmdletBinding()]
param(
  [switch]$BuildTests,
  [switch]$CpuOnly,
  [switch]$NoVision,
  [string]$BuildDir = "build-win11",
  [string]$VisionBuildDir = "build-win11-vision"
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

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
  $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
  if (-not $vsPath) {
    Write-Warning "未检测到 MSVC C++ Build Tools，请安装 Visual Studio 2022（使用 C++ 的桌面开发）。"
  }
}

$cudaFlag = if ($CpuOnly) { "OFF" } else { "ON" }
$testFlag = if ($BuildTests) { "ON" } else { "OFF" }

Write-Host "==> Configuring Qwen3.8 strata engine (CUDA=$cudaFlag, arch=sm_89, tests=$testFlag)..." -ForegroundColor Cyan
cmake -S engine -B $BuildDir -A x64 `
  "-DSTRATA_ENABLE_CUDA=$cudaFlag" `
  "-DCMAKE_CUDA_ARCHITECTURES=89" `
  "-DSTRATA_BUILD_TESTS=$testFlag"
if ($LASTEXITCODE -ne 0) { throw "Engine CMake configure 失败。" }

Write-Host "==> Building strata engine (Release)..." -ForegroundColor Cyan
cmake --build $BuildDir --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "Engine CMake build 失败。" }

if ($BuildTests) {
  Write-Host "==> Running Engine CTest..." -ForegroundColor Cyan
  ctest --test-dir $BuildDir -C Release --output-on-failure
  if ($LASTEXITCODE -ne 0) { throw "Engine CTest 存在失败用例。" }
}

if (-not $NoVision) {
  Write-Host "==> Configuring strata-vision (CUDA=$cudaFlag, arch=sm_89, tests=$testFlag)..." -ForegroundColor Cyan
  cmake -S terminal/tools/vision -B $VisionBuildDir -A x64 `
    "-DSTRATA_VISION_CUDA=$cudaFlag" `
    "-DCMAKE_CUDA_ARCHITECTURES=89" `
    "-DSTRATA_VISION_TESTS=$testFlag"
  if ($LASTEXITCODE -ne 0) { throw "Vision CMake configure 失败。" }

  Write-Host "==> Building strata-vision (Release)..." -ForegroundColor Cyan
  cmake --build $VisionBuildDir --config Release --parallel
  if ($LASTEXITCODE -ne 0) { throw "Vision CMake build 失败。" }

  if ($BuildTests) {
    Write-Host "==> Running Vision CTest..." -ForegroundColor Cyan
    ctest --test-dir $VisionBuildDir -C Release --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Vision CTest 存在失败用例。" }
  }
}

Write-Host ""
if (-not $CpuOnly) {
  Write-Host "编译完成: $BuildDir\Release\strata.exe" -ForegroundColor Green
  if (-not $NoVision) {
    Write-Host "视觉编码器: $VisionBuildDir\Release\strata-vision.exe" -ForegroundColor Green
  }
  Write-Host "下一步安装 Python 依赖并启动 API 服务:" -ForegroundColor Cyan
  Write-Host "  pip install -r terminal\requirements.txt"
  Write-Host "  python serve_qwen38.py --mock --port 8080"
  Write-Host "  python serve_qwen38.py --model D:\models\Qwen3.8-Flash-Next-IQ2_XS-00001-of-00002.gguf --port 8080"
} else {
  Write-Host "CPU 宿主库与测试构建完成 ($BuildDir)。" -ForegroundColor Green
}
