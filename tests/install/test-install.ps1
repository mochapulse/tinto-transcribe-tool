# Installer tests for install/install.ps1 (T27). Usage:
#   powershell.exe -NoProfile -ExecutionPolicy Bypass -File test-install.ps1 -Installer <install.ps1> -Tinto <tinto.exe> -Scratch <dir>
# Everything runs under -Scratch with a temporary prefix and TINTO_HOME, using local packages
# only (no network). The installer runs in the same PowerShell host (32-bit or 64-bit) as this
# test. TINTO_ENV_KEY points the installer's user PATH at a temporary registry key, removed when
# the test finishes, so the real user PATH is never written.
param(
    [Parameter(Mandatory)][string]$Installer,
    [Parameter(Mandatory)][string]$Tinto,
    [Parameter(Mandatory)][string]$Scratch
)
$ErrorActionPreference = 'Stop'
$Installer = (Resolve-Path -LiteralPath $Installer).Path
$Tinto = (Resolve-Path -LiteralPath $Tinto).Path
if (Test-Path -LiteralPath $Scratch) { Remove-Item -LiteralPath $Scratch -Recurse -Force }
New-Item -ItemType Directory -Path $Scratch | Out-Null
$Scratch = (Resolve-Path -LiteralPath $Scratch).Path

function Fail($message) { throw "FAIL: $message" }

# Windows PowerShell 5.1 started from PowerShell 7 (a CI step, ctest) inherits PSModulePath entries of
# PowerShell 7 and cannot load its own utility module (Get-FileHash); use the machine and user paths.
$env:PSModulePath = (@([Environment]::GetEnvironmentVariable('PSModulePath', 'User'),
    [Environment]::GetEnvironmentVariable('PSModulePath', 'Machine')) | Where-Object { $_ }) -join ';'

$prefix = Join-Path $Scratch 'prefix'
$aliasPrefix = Join-Path $Scratch 'prefix junction'
$env:TINTO_HOME = Join-Path $Scratch 'home'
# The Start menu shortcut goes under this scratch folder, not the user's.
$env:APPDATA = Join-Path $Scratch 'appdata'
$shortcut = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\tinto.lnk'
function Get-ShortcutTarget { (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut).TargetPath }
$savedSkip = $env:TINTO_SKIP_OS_CHECK
Remove-Item Env:TINTO_SKIP_OS_CHECK -ErrorAction SilentlyContinue
foreach ($name in 'TINTO_PREFIX', 'TINTO_UPDATE', 'TINTO_UNINSTALL', 'TINTO_BRANCH', 'TINTO_RELEASE', 'TINTO_MINIMAL') {
    Remove-Item "Env:$name" -ErrorAction SilentlyContinue
}
$installDir = Join-Path $prefix 'tinto'
$ps = (Get-Process -Id $PID).Path

$envKeyName = 'Software\tinto-install-test-' + [guid]::NewGuid().ToString('N')
$env:TINTO_ENV_KEY = $envKeyName
function Get-RawPath($subKey) {
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($subKey)
    if (-not $key -or $key.GetValueNames() -notcontains 'Path') { return '<none>' }
    try { return "$($key.GetValueKind('Path')) $($key.GetValue('Path', '', 'DoNotExpandEnvironmentNames'))" }
    finally { $key.Close() }
}
function Set-TestPath([string]$value, [string]$kind) {
    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($envKeyName)
    try { $key.SetValue('Path', $value, $kind) } finally { $key.Close() }
}
$realPath = Get-RawPath 'Environment'
$seedPath = '%USERPROFILE%\bin;C:\Tools'
Set-TestPath $seedPath 'ExpandString'

function New-TestPackage($name, $extras) {
    $dir = Join-Path $Scratch "bundle-$name"
    New-Item -ItemType Directory -Path $dir | Out-Null
    Copy-Item -LiteralPath $Tinto -Destination (Join-Path $dir 'tinto.exe')
    # A diarization build needs its runtime DLLs next to tinto.exe (they are in the same folder).
    Get-ChildItem -LiteralPath (Split-Path $Tinto) -File |
        Where-Object { $_.Extension -in '.dll', '.manifest' } | Copy-Item -Destination $dir
    foreach ($extra in $extras) {
        $target = Join-Path $dir $extra
        New-Item -ItemType Directory -Path (Split-Path $target) -Force | Out-Null
        Set-Content -LiteralPath $target -Value $name
    }
    $zip = Join-Path $Scratch "$name.zip"
    Compress-Archive -Path (Join-Path $dir '*') -DestinationPath $zip
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText("$zip.sha256", "$hash  $name.zip`n")
    return $zip
}

function Invoke-Installer([string[]]$arguments, [string]$hostPath = $ps) {
    $ErrorActionPreference = 'Continue'  # a rejected option writes to stderr; that is the result
    $output = & $hostPath -NoProfile -ExecutionPolicy Bypass -File $Installer @arguments 2>&1 | Out-String
    return @{ Code = $LASTEXITCODE; Output = $output }
}

function Start-FixtureProcess($path, $processArguments, $dataHome) {
    $info = [Diagnostics.ProcessStartInfo]::new($path, $processArguments)
    $info.UseShellExecute = $false
    $info.RedirectStandardInput = $true
    $info.RedirectStandardOutput = $true
    $info.EnvironmentVariables['TINTO_HOME'] = $dataHome
    return [Diagnostics.Process]::Start($info)
}

function Stop-FixtureProcess($process) {
    try {
        $process.StandardInput.Close()
        if (-not $process.WaitForExit(5000)) {
            $process.Kill()
            $process.WaitForExit()
        }
    } finally { $process.Dispose() }
}

try {
    # The OS check (Windows 11 x64) still rejects an unsupported system, and TINTO_SKIP_OS_CHECK=1 is the
    # only way around it. An architecture the installer does not support stands in for the unsupported system.
    $savedArchitecture = $env:PROCESSOR_ARCHITEW6432
    try {
        $env:PROCESSOR_ARCHITEW6432 = 'ARM64'
        $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
        if ($r.Code -eq 0 -or $r.Output -notmatch 'requires Windows 11 x64' -or $r.Output -notmatch 'TINTO_SKIP_OS_CHECK') {
            Fail "the OS check did not reject an unsupported system: $($r.Output)"
        }
        $env:TINTO_SKIP_OS_CHECK = '0'
        $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
        if ($r.Code -eq 0) { Fail "TINTO_SKIP_OS_CHECK=0 skipped the OS check: $($r.Output)" }
        $env:TINTO_SKIP_OS_CHECK = '1'
        $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
        if ($r.Code -ne 0 -or $r.Output -notmatch 'skipping the Windows 11 x64 check') {
            Fail "TINTO_SKIP_OS_CHECK=1 did not skip the OS check: $($r.Output)"
        }
    } finally {
        Remove-Item Env:TINTO_SKIP_OS_CHECK -ErrorAction SilentlyContinue
        if ($null -eq $savedArchitecture) { Remove-Item Env:PROCESSOR_ARCHITEW6432 -ErrorAction SilentlyContinue }
        else { $env:PROCESSOR_ARCHITEW6432 = $savedArchitecture }
    }
    # The rest runs where the CI runner is Windows Server: skip the check there, as the workflow does.
    if ($savedSkip -eq '1') { $env:TINTO_SKIP_OS_CHECK = '1' }

    $oldZip = New-TestPackage 'old' @('licenses\OLD-LICENSE', 'lib\libold.dll', 'old-only.txt', 'bench-table.json')
    $newZip = New-TestPackage 'new' @('licenses\NEW-LICENSE', 'bench-table.json', 'tinto-tray.exe')

    # Absence of any UI-less option.
    $source = Get-Content -LiteralPath $Installer -Raw
    $sh = Get-Content -LiteralPath (Join-Path (Split-Path $Installer) 'install.sh') -Raw
    if (($source + $sh) -match '(?i)no-?ui|ui-?less|headless') { Fail 'an installer mentions a UI-less install' }
    $r = Invoke-Installer @('-NoUi')
    if ($r.Code -eq 0 -or $r.Output -notmatch 'NoUi') { Fail "-NoUi was accepted: $($r.Output)" }

    # Fresh install of the old version.
    $r = Invoke-Installer @('-Minimal', '-Prefix', $prefix, '-Package', $oldZip)
    if ($r.Code -ne 0) { Fail "old install failed: $($r.Output)" }
    foreach ($f in 'tinto.exe', 'licenses\OLD-LICENSE', 'lib\libold.dll', 'old-only.txt', 'bench-table.json') {
        if (-not (Test-Path -LiteralPath (Join-Path $installDir $f))) { Fail "old install is missing $f" }
    }
    if (Test-Path -LiteralPath $shortcut) { Fail 'a package without the tray created a shortcut' }
    $profile = Join-Path $env:TINTO_HOME 'profile.json'
    if ((Get-RawPath $envKeyName) -cne "ExpandString $installDir;$seedPath") {
        Fail "install did not keep the %VAR% entry and value kind of PATH: $(Get-RawPath $envKeyName)"
    }
    if (-not (Test-Path -LiteralPath $profile)) { Fail 'init did not write the profile' }

    $jobDir = Join-Path $env:TINTO_HOME 'jobs\job-1'
    New-Item -ItemType Directory -Path $jobDir -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $jobDir 'audio.wav') -Value 'audio'
    Set-Content -LiteralPath (Join-Path $jobDir 'transcript.md') -Value 'text'
    # Downloaded models and the CUDA add-on live with the data, so no update fetches them again.
    foreach ($kept in 'models\model.bin', 'cuda\pin\ggml-cuda.dll') {
        $path = Join-Path $env:TINTO_HOME $kept
        New-Item -ItemType Directory -Path (Split-Path $path) -Force | Out-Null
        Set-Content -LiteralPath $path -Value $kept
    }
    function Get-DataHash {
        (Get-ChildItem -LiteralPath $env:TINTO_HOME -Recurse -File | Sort-Object FullName |
            ForEach-Object { (Get-FileHash $_.FullName -Algorithm SHA256).Hash + ' ' + $_.FullName.Substring($env:TINTO_HOME.Length) }) -join "`n"
    }
    # An unrelated live PID in stale job data must not block maintenance.
    $job = @{
        version = 1; tinto_version = '0.3.0'; id = 'job-1'; created = '2026-12-20T00:00:00Z'
        config = '{}'; committed_frames = 0; models = @{ transcription = ''; diarization = '' }
        stages = @{
            record = @{ state = 'complete'; percent = 100; checkpoint = ''; error = '' }
            transcribe = @{ state = 'running'; percent = 25; checkpoint = ''; error = '' }
            diarize = @{ state = 'pending'; percent = 0; checkpoint = ''; error = '' }
        }
    }
    Set-Content -LiteralPath (Join-Path $jobDir 'job.json') -Value ($job | ConvertTo-Json -Depth 5) -Encoding ASCII
    $workerPid = Join-Path $jobDir 'transcribe.pid'
    Set-Content -LiteralPath $workerPid -Value $PID -Encoding ASCII
    New-Item -ItemType Junction -Path $aliasPrefix -Target $prefix | Out-Null
    # Hold a real process of this installation under a different data home.
    $workerHome = Join-Path $Scratch 'worker home'
    New-Item -ItemType Directory -Path $workerHome | Out-Null
    $nestedInstall = Join-Path $installDir 'nested'
    New-Item -ItemType Directory -Path $nestedInstall | Out-Null
    $installedExe = Join-Path $installDir 'tinto.exe'
    $nestedExe = Join-Path $nestedInstall 'tinto.exe'
    New-Item -ItemType HardLink -Path $nestedExe -Target $installedExe | Out-Null
    Get-ChildItem -LiteralPath $installDir -File |
        Where-Object { $_.Extension -in '.dll', '.manifest' } | Copy-Item -Destination $nestedInstall
    $powershell32 = Join-Path $env:WINDIR 'SysWOW64\WindowsPowerShell\v1.0\powershell.exe'
    foreach ($workerExe in $installedExe, $nestedExe) {
        # The nested case exercises a 32-bit installer inspecting a 64-bit worker.
        $installerHost = if ($workerExe -eq $nestedExe -and (Test-Path -LiteralPath $powershell32)) {
            $powershell32
        } else { $ps }
        $worker = Start-FixtureProcess $workerExe 'serve' $workerHome
        try {
            $worker.StandardInput.WriteLine('{"jsonrpc":"2.0","id":1,"method":"protocol_version"}')
            $ready = $worker.StandardOutput.ReadLineAsync()
            if (-not $ready.Wait(10000) -or $ready.Result -notmatch '"result"') {
                Fail 'the real tinto process did not answer'
            }
            $activeData = Get-DataHash
            foreach ($testedPrefix in $prefix, $aliasPrefix) {
                foreach ($arguments in @(@('-Minimal', '-Package', $newZip), @('-Uninstall'))) {
                    $r = Invoke-Installer (@('-Prefix', $testedPrefix) + $arguments) $installerHost
                    if ($r.Code -eq 0 -or $r.Output -notmatch 'active\s+installation') {
                        Fail "operation accepted a live process at $testedPrefix, or failed after starting removal: $($r.Output)"
                    }
                    if (-not (Test-Path -LiteralPath (Join-Path $installDir 'old-only.txt'))) {
                        Fail "the active guard removed an installation file through $testedPrefix"
                    }
                }
            }
        } finally { Stop-FixtureProcess $worker }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $installDir 'old-only.txt')) -or (Get-DataHash) -ne $activeData) {
        Fail 'the active guard changed the installation or job data'
    }
    $before = Get-DataHash

    # An inactive, damaged executable can be replaced through the junction.
    Set-Content -LiteralPath (Join-Path $installDir 'tinto.exe') -Value 'invalid executable fixture' -Encoding ASCII
    $r = Invoke-Installer @('-Minimal', '-Prefix', $aliasPrefix, '-Package', $newZip)
    if ($r.Code -ne 0) { Fail "update through inactive junction failed: $($r.Output)" }
    if ($r.Output -notmatch 'replaced the previous installation') { Fail 'update did not report the replacement' }
    foreach ($f in 'licenses\OLD-LICENSE', 'lib', 'old-only.txt') {
        if (Test-Path -LiteralPath (Join-Path $installDir $f)) { Fail "update left $f of the old version behind" }
    }
    $files = (Get-ChildItem -LiteralPath $installDir -Recurse -File | ForEach-Object { $_.FullName.Substring($installDir.Length + 1) } | Sort-Object) -join ' '
    # The shortcut, like the PATH entry, keeps the prefix as the user gave it, not the junction's target.
    if ((Get-ShortcutTarget) -ne (Join-Path $aliasPrefix 'tinto\tinto-tray.exe')) { Fail "the Start menu shortcut does not start the installed tray: $(Get-ShortcutTarget)" }
    $expected = (@('bench-table.json', 'licenses\NEW-LICENSE', 'tinto-tray.exe', 'tinto.exe') + @(Get-ChildItem -LiteralPath (Split-Path $Tinto) -File | Where-Object { $_.Extension -in '.dll', '.manifest' } | ForEach-Object Name) | Sort-Object) -join ' '
    if ($files -ne $expected) { Fail "the install does not hold exactly the new package: $files (expected $expected)" }
    if ((Get-Content -LiteralPath (Join-Path $installDir 'bench-table.json') -Raw).Trim() -ne 'new') { Fail 'the update did not replace the bench table' }
    if ((Get-DataHash) -ne $before) { Fail 'the data folder changed during the update' }

    # Uninstall removes the installation and keeps the data.
    $r = Invoke-Installer @('-Uninstall', '-Prefix', $aliasPrefix)
    if ($r.Code -ne 0) { Fail "uninstall failed: $($r.Output)" }
    if (Test-Path -LiteralPath $installDir) { Fail 'uninstall left files behind' }
    if (Test-Path -LiteralPath $shortcut) { Fail 'uninstall left the Start menu shortcut behind' }
    if ((Get-DataHash) -ne $before) { Fail 'the data folder changed during the uninstall' }
    $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
    if ($r.Code -ne 0 -or $r.Output -notmatch 'no tinto installation') { Fail 'a second uninstall is not a clean no-op' }

    # A prefix with spaces and characters outside the system code page: install, upgrade, uninstall.
    $unicodePrefix = Join-Path $Scratch ('pr' + [char]0xE9 + 'fix ' + [char]0x65E5 + [char]0x672C)
    $unicodeTray = Join-Path $unicodePrefix 'tinto\tinto-tray.exe'
    foreach ($attempt in 1, 2) {
        $r = Invoke-Installer @('-Minimal', '-Prefix', $unicodePrefix, '-Package', $newZip)
        if ($r.Code -ne 0) { Fail "install into a non-ASCII prefix failed: $($r.Output)" }
    }
    if (-not (Test-Path -LiteralPath $shortcut) -or -not (Test-Path -LiteralPath $unicodeTray)) {
        Fail 'no shortcut or tray in the non-ASCII prefix'
    }
    # Uninstalling another prefix keeps this shortcut.
    $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
    if ($r.Code -ne 0 -or -not (Test-Path -LiteralPath $shortcut)) { Fail "another prefix removed the shortcut: $($r.Output)" }
    $r = Invoke-Installer @('-Uninstall', '-Prefix', $unicodePrefix)
    if ($r.Code -ne 0 -or (Test-Path -LiteralPath $shortcut) -or (Test-Path -LiteralPath (Join-Path $unicodePrefix 'tinto'))) {
        Fail "uninstall from a non-ASCII prefix left something behind: $($r.Output)"
    }

    # Uninstall removes the whole folder even when tinto.exe is missing, and keeps the data.
    New-Item -ItemType Directory -Path (Join-Path $installDir 'lib') -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $installDir 'lib\leftover.dll') -Value 'x'
    $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
    if ($r.Code -ne 0) { Fail "uninstall without tinto.exe failed: $($r.Output)" }
    if (Test-Path -LiteralPath $installDir) { Fail 'uninstall without tinto.exe left the folder behind' }
    if ((Get-DataHash) -ne $before) { Fail 'the data folder changed during the uninstall without tinto.exe' }

    # An executable without the jobs command is still protected while it runs.
    New-Item -ItemType Directory -Path $installDir -Force | Out-Null
    $legacySource = @'
using System;
class LegacyTintoFixture {
    static int Main(string[] args) {
        if (args.Length == 1 && args[0] == "record") {
            Console.WriteLine("ready");
            Console.ReadLine();
            return 0;
        }
        Console.Error.WriteLine("legacy usage");
        return 2;
    }
}
'@
    $legacyExe = Join-Path $Scratch 'legacy-tinto.exe'
    Add-Type -TypeDefinition $legacySource -OutputAssembly $legacyExe -OutputType ConsoleApplication
    Copy-Item -LiteralPath $legacyExe -Destination (Join-Path $installDir 'tinto.exe')
    $legacyWorker = Start-FixtureProcess (Join-Path $installDir 'tinto.exe') 'record' $workerHome
    try {
        $ready = $legacyWorker.StandardOutput.ReadLineAsync()
        if (-not $ready.Wait(10000) -or $ready.Result -ne 'ready') { Fail 'legacy worker did not start' }
        $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
        if ($r.Code -eq 0 -or $r.Output -notmatch 'active\s+installation' -or $r.Output -match 'legacy usage') {
            Fail "legacy active guard did not quietly refuse uninstall: $($r.Output)"
        }
    } finally { Stop-FixtureProcess $legacyWorker }
    $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
    if ($r.Code -ne 0 -or (Test-Path -LiteralPath $installDir)) {
        Fail "inactive legacy executable prevented uninstall: $($r.Output)"
    }

    # Refuse data inside the install directory, including paths through a junction
    # and an as-yet-uncreated data home whose ancestor resolves there.
    $inner = Join-Path $installDir 'data'
    New-Item -ItemType Directory -Path $inner -Force | Out-Null
    $sentinel = Join-Path $inner 'keep.txt'
    Set-Content -LiteralPath $sentinel -Value 'keep'
    $aliasInner = Join-Path $aliasPrefix 'tinto\data'
    $savedHome = $env:TINTO_HOME
    try {
        foreach ($candidateHome in $inner, $aliasInner, (Join-Path $aliasInner 'not yet created\home')) {
            $env:TINTO_HOME = $candidateHome
            foreach ($arguments in @(@('-Minimal', '-Package', $newZip), @('-Uninstall'))) {
                $r = Invoke-Installer (@('-Prefix', $prefix) + $arguments)
                if ($r.Code -eq 0 -or $r.Output -notmatch 'TINTO_HOME' -or
                    $r.Output -notmatch [regex]::Escape($installDir)) {
                    Fail "installer accepted or misreported a TINTO_HOME inside the install folder: $($r.Output)"
                }
                if (-not (Test-Path -LiteralPath $sentinel)) {
                    Fail "data was removed through $candidateHome"
                }
            }
        }
    } finally { $env:TINTO_HOME = $savedHome }
    Remove-Item -LiteralPath $installDir -Recurse -Force
    # PATH keeps its %VAR% entries and value kind: REG_SZ stays REG_SZ, an entry written with a
    # variable counts as the install folder, and a missing PATH is created and removed again.
    $env:TINTO_TEST_PREFIX = $prefix
    foreach ($case in @(
            @{ Seed = '%TINTO_TEST_PREFIX%\tinto;%windir%'; Kind = 'ExpandString'; Installed = 'ExpandString %TINTO_TEST_PREFIX%\tinto;%windir%'; Removed = 'ExpandString %windir%' },
            @{ Seed = 'C:\Tools'; Kind = 'String'; Installed = "String $installDir;C:\Tools"; Removed = 'String C:\Tools' },
            @{ Seed = $null; Installed = "ExpandString $installDir"; Removed = '<none>' })) {
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKey($envKeyName, $false)
        if ($case.Seed) { Set-TestPath $case.Seed $case.Kind }
        $r = Invoke-Installer @('-Minimal', '-Prefix', $prefix, '-Package', $newZip)
        if ($r.Code -ne 0 -or (Get-RawPath $envKeyName) -cne $case.Installed) {
            Fail "PATH after install is '$(Get-RawPath $envKeyName)', expected '$($case.Installed)': $($r.Output)"
        }
        $r = Invoke-Installer @('-Uninstall', '-Prefix', $prefix)
        if ($r.Code -ne 0 -or (Get-RawPath $envKeyName) -cne $case.Removed) {
            Fail "PATH after uninstall is '$(Get-RawPath $envKeyName)', expected '$($case.Removed)': $($r.Output)"
        }
    }
    # Uninstalling through another spelling of the prefix (a junction, either way round) removes
    # the shortcut and the PATH entry, and nothing of an unrelated tinto folder.
    $otherEntry = Join-Path $Scratch 'other\tinto'
    foreach ($pair in @(@($prefix, $aliasPrefix), @($aliasPrefix, $prefix))) {
        Set-TestPath "$otherEntry;$seedPath" 'ExpandString'
        $r = Invoke-Installer @('-Minimal', '-Prefix', $pair[0], '-Package', $newZip)
        if ($r.Code -ne 0 -or -not (Test-Path -LiteralPath $shortcut)) { Fail "install at $($pair[0]) failed: $($r.Output)" }
        $r = Invoke-Installer @('-Uninstall', '-Prefix', $pair[1])
        if ($r.Code -ne 0 -or (Test-Path -LiteralPath $installDir)) { Fail "uninstall through $($pair[1]) failed: $($r.Output)" }
        if (Test-Path -LiteralPath $shortcut) { Fail "uninstall through $($pair[1]) left the Start menu shortcut: $($r.Output)" }
        if ((Get-RawPath $envKeyName) -cne "ExpandString $otherEntry;$seedPath") {
            Fail "PATH after uninstall through $($pair[1]) is '$(Get-RawPath $envKeyName)': $($r.Output)"
        }
    }
    if ((Get-RawPath 'Environment') -cne $realPath) { Fail 'the test changed the real user PATH' }
    Write-Output 'install tests: ok'
} finally {
    # Uninstall the temporary prefixes (their Start menu shortcut is under scratch) and drop the key.
    $ErrorActionPreference = 'Continue'  # a cleanup error must not hide the failure that got us here
    if (Test-Path -LiteralPath $aliasPrefix) {
        & $ps -NoProfile -ExecutionPolicy Bypass -File $Installer -Uninstall -Prefix $aliasPrefix *> $null
    }
    & $ps -NoProfile -ExecutionPolicy Bypass -File $Installer -Uninstall -Prefix $prefix *> $null
    [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKey($envKeyName, $false)
    Remove-Item Env:TINTO_ENV_KEY, Env:TINTO_TEST_PREFIX -ErrorAction SilentlyContinue
}
