param([Parameter(Mandatory=$true)][string]$Tinto)

$ErrorActionPreference = 'Stop'
# A 32-bit PowerShell (a 32-bit CTest starts one) cannot list the modules of a 64-bit process.
if ($env:PROCESSOR_ARCHITEW6432) {
    & (Join-Path $env:WINDIR 'Sysnative\WindowsPowerShell\v1.0\powershell.exe') -NoProfile `
        -ExecutionPolicy Bypass -File $PSCommandPath -Tinto $Tinto
    exit $LASTEXITCODE
}
$start = New-Object System.Diagnostics.ProcessStartInfo
$start.FileName = $Tinto
$start.Arguments = 'serve'
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardInput = $true
$start.RedirectStandardOutput = $true
$start.RedirectStandardError = $true
$process = [System.Diagnostics.Process]::Start($start)
try {
    $process.StandardInput.WriteLine('{"jsonrpc":"2.0","id":1,"method":"protocol_version"}')
    $response = $process.StandardOutput.ReadLine() | ConvertFrom-Json
    if ($response.id -ne 1 -or -not $response.result.version) {
        throw 'Installed tinto did not respond to protocol_version'
    }
    $runtime = @($process.Modules | Where-Object ModuleName -eq 'onnxruntime.dll')
    $expected = Join-Path (Split-Path -Parent $Tinto) 'onnxruntime.dll'
    if ($runtime.Count -ne 1 -or [IO.Path]::GetFullPath($runtime[0].FileName) -ne [IO.Path]::GetFullPath($expected)) {
        throw "Expected ONNX Runtime from $expected, got $($runtime.FileName)"
    }
} finally {
    $process.StandardInput.Close()
    if (-not $process.WaitForExit(2000)) { $process.Kill() }
    $process.Dispose()
}
