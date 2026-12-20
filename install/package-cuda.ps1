# Bundle NVIDIA CUDA runtime DLLs needed by the optional ggml backend.
param(
    [Parameter(Mandatory = $true)][string]$Stage,
    [Parameter(Mandatory = $true)][string]$Cuda
)
$ErrorActionPreference = 'Stop'
foreach ($name in @('ggml-cuda.dll', 'tinto-cuda-probe.exe')) {
    if (-not (Test-Path -LiteralPath (Join-Path $Stage $name) -PathType Leaf)) { throw "Missing staged file: $name" }
}
$license = Join-Path $Cuda 'LICENSE'
if (-not (Test-Path -LiteralPath $license -PathType Leaf)) { throw 'Missing CUDA toolkit license' }
foreach ($name in @('cudart64_13.dll', 'cublas64_13.dll', 'cublasLt64_13.dll')) {
    $source = Join-Path (Join-Path (Join-Path $Cuda 'bin') 'x64') $name
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { $source = Join-Path (Join-Path $Cuda 'bin') $name }
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing CUDA runtime: $name" }
    Copy-Item -LiteralPath $source -Destination (Join-Path $Stage $name)
}
$licenses = Join-Path $Stage 'licenses'
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
Copy-Item -LiteralPath $license -Destination (Join-Path $licenses 'NVIDIA-CUDA-LICENSE.txt')
