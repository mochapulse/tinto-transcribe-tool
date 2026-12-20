$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('tinto-cuda-test-' + [Guid]::NewGuid())
try {
    $stage = Join-Path $tmp 'stage with spaces'
    $cuda = Join-Path $tmp 'cuda with spaces'
    New-Item -ItemType Directory -Force -Path $stage, (Join-Path $cuda 'bin\x64') | Out-Null
    foreach ($name in @('ggml-cuda.dll', 'tinto-cuda-probe.exe')) {
        Set-Content -LiteralPath (Join-Path $stage $name) -Value $name
    }
    Set-Content -LiteralPath (Join-Path $cuda 'LICENSE') -Value 'license'
    foreach ($name in @('cudart64_13.dll', 'cublas64_13.dll', 'cublasLt64_13.dll')) {
        Set-Content -LiteralPath (Join-Path (Join-Path $cuda 'bin\x64') $name) -Value $name
    }
    & (Join-Path $root 'install\package-cuda.ps1') -Stage $stage -Cuda $cuda
    foreach ($name in @('cudart64_13.dll', 'cublas64_13.dll', 'cublasLt64_13.dll')) {
        if ((Get-FileHash -LiteralPath (Join-Path $stage $name)).Hash -ne (Get-FileHash -LiteralPath (Join-Path (Join-Path $cuda 'bin\x64') $name)).Hash) { throw "File mismatch: $name" }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $stage 'licenses\NVIDIA-CUDA-LICENSE.txt'))) { throw 'License missing' }
    Remove-Item -LiteralPath (Join-Path (Join-Path $cuda 'bin\x64') 'cublas64_13.dll')
    $failed = $false
    try { & (Join-Path $root 'install\package-cuda.ps1') -Stage $stage -Cuda $cuda } catch { $failed = $true }
    if (-not $failed) { throw 'Missing CUDA runtime was accepted' }
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
