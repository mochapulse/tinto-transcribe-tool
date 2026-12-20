# Fetch unmodified NVIDIA CUDA 13 runtime components and verify pinned archives.
param([Parameter(Mandatory = $true)][string]$Destination)
$ErrorActionPreference = 'Stop'
$base = 'https://developer.download.nvidia.com/compute/cuda/redist'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('tinto-cuda-' + [Guid]::NewGuid())
New-Item -ItemType Directory -Force -Path $Destination, $tmp | Out-Null
try {
    $archives = @(
        @{ Path = 'cuda_cudart/windows-x86_64/cuda_cudart-windows-x86_64-13.1.80-archive.zip'; Hash = 'e6f76dba2be1850a08168e90d868b12368aacb6c7d71871efb019f2d9648e877' },
        @{ Path = 'libcublas/windows-x86_64/libcublas-windows-x86_64-13.2.1.1-archive.zip'; Hash = 'b00be5cda504da494a5f6b72a24f53254f97d4d47e8933ecc3993ad58b6b2ad2' }
    )
    foreach ($item in $archives) {
        $file = Join-Path $tmp 'archive.zip'
        $extracted = Join-Path $tmp 'extracted'
        Invoke-WebRequest -Uri "$base/$($item.Path)" -OutFile $file
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash.ToLowerInvariant() -ne $item.Hash) { throw 'CUDA runtime archive hash mismatch' }
        Expand-Archive -LiteralPath $file -DestinationPath $extracted
        $dirs = @(Get-ChildItem -LiteralPath $extracted -Directory)
        if ($dirs.Count -ne 1) { throw 'Unexpected CUDA runtime archive layout' }
        Copy-Item -Path (Join-Path $dirs[0].FullName '*') -Destination $Destination -Recurse -Force
        Remove-Item -LiteralPath $file, $extracted -Recurse -Force
    }
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
