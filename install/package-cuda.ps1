# Bundle NVIDIA CUDA runtime DLLs needed by the optional ggml backend.
param(
    [Parameter(Mandatory = $true)][string]$Stage,
    [Parameter(Mandatory = $true)][string]$Cuda
)
$ErrorActionPreference = 'Stop'
foreach ($name in @('ggml-cuda.dll', 'tinto-cuda-probe.exe')) {
    $file = Get-Item -LiteralPath (Join-Path $Stage $name)
    if ($file.PSIsContainer -or $file.Length -eq 0) { throw "Invalid staged file: $name" }
}
foreach ($name in @('cudart64_13.dll', 'cublas64_13.dll', 'cublasLt64_13.dll')) {
    $source = Join-Path (Join-Path (Join-Path $Cuda 'bin') 'x64') $name
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { $source = Join-Path (Join-Path $Cuda 'bin') $name }
    $file = Get-Item -LiteralPath $source
    if ($file.PSIsContainer -or $file.Length -eq 0) { throw "Invalid CUDA runtime: $name" }
    Copy-Item -LiteralPath $source -Destination (Join-Path $Stage $name)
}
$licenses = Join-Path $Stage 'licenses'
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
foreach ($name in @('NVIDIA-CUDA-RUNTIME-LICENSE.txt', 'NVIDIA-CUBLAS-LICENSE.txt')) {
    $notice = Get-Item -LiteralPath (Join-Path (Join-Path $Cuda 'licenses') $name)
    if ($notice.PSIsContainer -or $notice.Length -eq 0) { throw "Invalid CUDA license: $name" }
    Copy-Item -LiteralPath $notice.FullName -Destination (Join-Path $licenses $name)
}
