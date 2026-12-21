# Fetch unmodified NVIDIA CUDA 13 runtime components and verify pinned archives.
param([Parameter(Mandatory = $true)][string]$Destination)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$base = 'https://developer.download.nvidia.com/compute/cuda/redist'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('tinto-cuda-' + [Guid]::NewGuid())
New-Item -ItemType Directory -Force -Path $Destination, $tmp | Out-Null
try {
    $archives = @(
        @{ Path = 'cuda_cudart/windows-x86_64/cuda_cudart-windows-x86_64-13.1.80-archive.zip'; Hash = 'e6f76dba2be1850a08168e90d868b12368aacb6c7d71871efb019f2d9648e877'; Notice = 'NVIDIA-CUDA-RUNTIME-LICENSE.txt' },
        @{ Path = 'libcublas/windows-x86_64/libcublas-windows-x86_64-13.2.1.1-archive.zip'; Hash = 'b00be5cda504da494a5f6b72a24f53254f97d4d47e8933ecc3993ad58b6b2ad2'; Notice = 'NVIDIA-CUBLAS-LICENSE.txt' }
    )
    if ($env:TINTO_CUDA_BUILD_TOOLKIT -eq '1') {
        $archives += @(
            @{ Path = 'cuda_nvcc/windows-x86_64/cuda_nvcc-windows-x86_64-13.1.115-archive.zip'; Hash = 'cd3865bed3035f8773e4a6b6a83e78c57d704fdd136707e2d4813dda9b39e416' },
            @{ Path = 'cuda_crt/windows-x86_64/cuda_crt-windows-x86_64-13.1.115-archive.zip'; Hash = '70ceb7b7c5ef29fab700000fd0b127b7ffd4c8a78eac413ed2c39eb94437580c' },
            @{ Path = 'cuda_cccl/windows-x86_64/cuda_cccl-windows-x86_64-13.1.115-archive.zip'; Hash = '23dd0b6cde26c5a3c9a86e9e29f4067449e32e0e6e220c2a9ffbaeee32277db3' },
            @{ Path = 'libnvvm/windows-x86_64/libnvvm-windows-x86_64-13.1.115-archive.zip'; Hash = '79467dd741bb2e13b63370446d0049e6a382b0955b001ab65f2fb37a6a0ff9b7' }
        )
    }
    foreach ($item in $archives) {
        $file = Join-Path $tmp 'archive.zip'
        $extracted = Join-Path $tmp 'extracted'
        & curl.exe --fail --location --retry 3 --output $file "$base/$($item.Path)"
        if ($LASTEXITCODE -ne 0) { throw "CUDA runtime download failed: $($item.Path)" }
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash.ToLowerInvariant() -ne $item.Hash) { throw 'CUDA runtime archive hash mismatch' }
        Expand-Archive -LiteralPath $file -DestinationPath $extracted
        $dirs = @(Get-ChildItem -LiteralPath $extracted -Directory)
        if ($dirs.Count -ne 1) { throw 'Unexpected CUDA runtime archive layout' }
        if ($item.Notice) {
            $license = Get-Item -LiteralPath (Join-Path $dirs[0].FullName 'LICENSE')
            if ($license.Length -eq 0) { throw "Empty CUDA license: $($item.Path)" }
            $licenses = Join-Path $Destination 'licenses'
            New-Item -ItemType Directory -Force -Path $licenses | Out-Null
            Copy-Item -LiteralPath $license.FullName -Destination (Join-Path $licenses $item.Notice) -Force
        }
        Copy-Item -Path (Join-Path $dirs[0].FullName '*') -Destination $Destination -Recurse -Force
        Remove-Item -LiteralPath $file, $extracted -Recurse -Force
    }
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
