#Requires -Version 5.1
<#
.SYNOPSIS
    tinto installer for Windows 11 x64. Nothing is cloned or built.
.DESCRIPTION
    Installs the latest GitHub release by default. -Main or -Branch install the latest verified
    package CI built for a branch (a rolling pre-release named branch-<name>), with no release
    needed; -Release picks a tag.

        irm https://raw.githubusercontent.com/mochapulse/tinto-transcribe-tool/main/install/install.ps1 | iex

    A piped script cannot take parameters. Use environment variables instead:
        $env:TINTO_BRANCH = 'feat/mybranch'; irm <raw install.ps1 url> | iex
    or a script block:
        & ([scriptblock]::Create((irm <raw install.ps1 url>))) -Main

    Environment variables (used when the matching parameter is not given):
        TINTO_BRANCH, TINTO_RELEASE, TINTO_PREFIX, TINTO_UPDATE=1, TINTO_UNINSTALL=1,
        TINTO_MINIMAL=1, GITHUB_TOKEN (API rate limits)
        TINTO_SKIP_OS_CHECK=1 skips the Windows 11 x64 check. It is meant for CI runners and
        unsupported systems; tinto is only tested on Windows 11 x64.
.PARAMETER Minimal
    Skip the model downloads (-n).
.PARAMETER Release
    Install this release tag, for example v0.1.1 (-v, -Version).
.PARAMETER Main
    Install the latest CI package of main.
.PARAMETER Branch
    Install the latest CI package of this branch, for example feat/mybranch.
.PARAMETER Package
    Install a local ZIP with its .sha256 file alongside (-p).
.PARAMETER Prefix
    Install under <Prefix>\tinto. Default: %LOCALAPPDATA%\Programs\tinto.
.PARAMETER Update
    Install the latest release only when it is newer than what is installed.
.PARAMETER Uninstall
    Remove the installation, its PATH entry and its Start menu shortcut. Data in %USERPROFILE%\.tinto (or $env:TINTO_HOME) is kept.
    An install or update first removes every file of the installed version, then installs the
    new one; it never changes the data folder and never migrates data.
.EXAMPLE
    .\install.ps1 -Branch feat/mybranch -Minimal
#>
[CmdletBinding()]
param(
    [Alias('n')][switch]$Minimal,
    [Alias('v', 'Release')][string]$Version,
    [switch]$Main,
    [string]$Branch,
    [Alias('p')][string]$Package,
    [string]$Prefix,
    [switch]$Update,
    [switch]$Uninstall,
    [Alias('h')][switch]$Help
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$repo = 'mochapulse/tinto-transcribe-tool'

if ($Help) {
    Write-Output @'
Usage: install.ps1 [-Minimal] [-Release TAG | -Main | -Branch NAME | -Package ARCHIVE]
                   [-Prefix DIR] [-Update] [-Uninstall]
  -n, -Minimal          Skip the model downloads.
  -v, -Release TAG      Install a specific tag instead of the latest release (-Version works too).
  -Main                 Install the latest CI package of main (no release needed).
  -Branch NAME          Install the latest CI package of a branch, e.g. feat/mybranch.
  -p, -Package ARCHIVE  Install a local ZIP with its .sha256 file alongside.
  -Prefix DIR           Install under DIR\tinto (default %LOCALAPPDATA%\Programs\tinto).
  -Update               Install the latest release only when it is newer than the installed one.
  -Uninstall            Remove tinto, its PATH entry and shortcut; %USERPROFILE%\.tinto is kept.
Environment (for `irm | iex`): TINTO_BRANCH, TINTO_RELEASE, TINTO_PREFIX, TINTO_UPDATE=1,
TINTO_UNINSTALL=1, TINTO_MINIMAL=1, GITHUB_TOKEN.
TINTO_SKIP_OS_CHECK=1 skips the Windows 11 x64 check (for CI and unsupported systems only).
'@
    return
}

if (-not $Branch -and $env:TINTO_BRANCH) { $Branch = $env:TINTO_BRANCH }
if (-not $Version -and $env:TINTO_RELEASE) { $Version = $env:TINTO_RELEASE }
if (-not $Prefix -and $env:TINTO_PREFIX) { $Prefix = $env:TINTO_PREFIX }
if ($env:TINTO_UPDATE -eq '1') { $Update = $true }
if ($env:TINTO_UNINSTALL -eq '1') { $Uninstall = $true }
if ($env:TINTO_MINIMAL -eq '1') { $Minimal = $true }

if ($Main) {
    if ($Branch -and $Branch -ne 'main') { throw '-Main and -Branch cannot be combined.' }
    $Branch = 'main'
}
$selectors = @($Version, $Branch, $Package) | Where-Object { $_ }
if ($selectors.Count -gt 1) { throw 'Use only one of -Release, -Main/-Branch, and -Package.' }
if ($Update -and ($Branch -or $Package)) { throw '-Update works with releases only.' }
if ($Uninstall -and ($selectors.Count -or $Update)) { throw '-Uninstall cannot be combined with an install option.' }
if ($Branch -and $Branch -notmatch '^[A-Za-z0-9._/-]+$') { throw 'Invalid branch name.' }
if ($Version -and -not $Version.StartsWith('v')) { $Version = "v$Version" }

$os = Get-CimInstance Win32_OperatingSystem
$architecture = if ($env:PROCESSOR_ARCHITEW6432) {
    $env:PROCESSOR_ARCHITEW6432
} else {
    $env:PROCESSOR_ARCHITECTURE
}
if ($env:TINTO_SKIP_OS_CHECK -eq '1') {
    Write-Output "install: TINTO_SKIP_OS_CHECK=1, skipping the Windows 11 x64 check (build $($os.BuildNumber), $architecture)"
} elseif ([int]$os.BuildNumber -lt 22000 -or [int]$os.ProductType -ne 1 -or $architecture -ne 'AMD64') {
    throw 'tinto requires Windows 11 x64. (Set TINTO_SKIP_OS_CHECK=1 to skip this check on CI or an unsupported system.)'
} else {
    Write-Output "install: detected Windows 11 x64 (build $($os.BuildNumber))"
}

# The installation always lives in its own "tinto" folder, so -Prefix can never point a
# removal at a shared directory.
$root = if ($Prefix) { [IO.Path]::GetFullPath($Prefix) } else { Join-Path $env:LOCALAPPDATA 'Programs' }
$destination = Join-Path $root 'tinto'
$exe = Join-Path $destination 'tinto.exe'

# Removing the install folder must never remove the data folder.
$dataDir = [IO.Path]::GetFullPath($(if ($env:TINTO_HOME) { $env:TINTO_HOME } else { Join-Path $env:USERPROFILE '.tinto' }))

function Get-FinalInstallPath([string]$path) {
    if (-not ('TintoInstaller.InstallPath' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace TintoInstaller {
    public static class InstallPath {
        const uint ShareAll = 7;
        const uint OpenExisting = 3;
        const uint BackupSemantics = 0x02000000;
        const uint ProcessQueryLimitedInformation = 0x1000;
        const int InsufficientBuffer = 122;

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        static extern SafeFileHandle CreateFileW(string path, uint access, uint share,
            IntPtr security, uint disposition, uint flags, IntPtr template);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        static extern uint GetFinalPathNameByHandleW(SafeFileHandle file, StringBuilder path,
            uint length, uint flags);

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern SafeProcessHandle OpenProcess(uint access, bool inherit, uint processId);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
        static extern bool QueryFullProcessImageNameW(SafeProcessHandle process, uint flags,
            StringBuilder path, ref uint length);

        public static string ProcessImage(uint processId) {
            // Query the process image directly. Process.MainModule cannot report
            // a 64-bit executable from a 32-bit PowerShell host.
            using (var process = OpenProcess(ProcessQueryLimitedInformation, false, processId)) {
                if (process.IsInvalid) return null;
                var path = new StringBuilder(512);
                uint size = (uint)path.Capacity;
                if (QueryFullProcessImageNameW(process, 0, path, ref size)) return path.ToString();
                if (Marshal.GetLastWin32Error() != InsufficientBuffer) return null;
                path.Capacity = 32768;
                size = (uint)path.Capacity;
                return QueryFullProcessImageNameW(process, 0, path, ref size) ? path.ToString() : null;
            }
        }

        public static string Resolve(string path) {
            // Metadata-only access follows junctions and symlinks. Backup semantics
            // also lets CreateFileW open existing directories.
            using (var file = CreateFileW(path, 0, ShareAll, IntPtr.Zero, OpenExisting, BackupSemantics, IntPtr.Zero)) {
                if (file.IsInvalid) return null;
                var finalPath = new StringBuilder(512);
                uint count = GetFinalPathNameByHandleW(file, finalPath, (uint)finalPath.Capacity, 0);
                if (count >= finalPath.Capacity) {
                    finalPath.Capacity = (int)count;
                    count = GetFinalPathNameByHandleW(file, finalPath, (uint)finalPath.Capacity, 0);
                }
                return count > 0 && count < finalPath.Capacity ? finalPath.ToString() : null;
            }
        }
    }
}
'@
    }
    return [TintoInstaller.InstallPath]::Resolve($path)
}

function Resolve-InstallPath([string]$path) {
    $absolute = [IO.Path]::GetFullPath($path)
    $current = if ($absolute -eq [IO.Path]::GetPathRoot($absolute)) { $absolute } else { $absolute.TrimEnd('\') }
    $suffix = [System.Collections.Generic.Stack[string]]::new()
    while ($current) {
        $resolved = Get-FinalInstallPath $current
        if ($resolved) {
            foreach ($part in $suffix) { $resolved = $resolved.TrimEnd('\') + '\' + $part }
            return $resolved.TrimEnd('\')
        }
        $parent = [IO.Path]::GetDirectoryName($current)
        if (-not $parent) { break }
        $suffix.Push([IO.Path]::GetFileName($current))
        $current = $parent
    }
    return $absolute.TrimEnd('\')
}

function Test-InsideInstall([string]$data, [string]$install) {
    return $data -eq $install -or $data.StartsWith($install + '\', [StringComparison]::OrdinalIgnoreCase)
}

function Assert-DataOutsideInstall {
    if ((Test-InsideInstall ($dataDir.TrimEnd('\')) ($destination.TrimEnd('\'))) -or
        (Test-InsideInstall (Resolve-InstallPath $dataDir) (Resolve-InstallPath $destination))) {
        throw "ERROR: TINTO_HOME ($dataDir) is inside the install folder ($destination); nothing was changed. Choose another TINTO_HOME or -Prefix."
    }
}

Assert-DataOutsideInstall

function Assert-NotRunning {
    # Check image paths anywhere in this physical installation, regardless
    # of the process name, data home or CLI version.
    if (-not (Test-Path -LiteralPath $destination -PathType Container)) { return }
    $installedPath = Get-FinalInstallPath $destination
    foreach ($process in (Get-Process -ErrorAction SilentlyContinue)) {
        $processPath = [TintoInstaller.InstallPath]::ProcessImage($process.Id)
        if (-not $processPath) { continue }
        $physicalPath = if ($installedPath) { Get-FinalInstallPath $processPath }
        $inside = if ($physicalPath) {
            Test-InsideInstall $physicalPath $installedPath
        } else {
            Test-InsideInstall $processPath $destination
        }
        if ($inside) { throw 'Stop running tinto processes before changing an active installation (quit the tray from its menu).' }
    }
}

# Whether a folder is the install folder under any spelling (a junction, a symlink, a short name).
# The installer's folder is always called tinto, so other names are never probed (a PATH may hold
# unreachable network folders). $physical is the resolved install folder, taken before removal.
function Test-SameInstallFolder([string]$folder, [string]$physical) {
    try {
        $folder = $folder.TrimEnd('\')
        if (-not [IO.Path]::IsPathRooted($folder) -or [IO.Path]::GetFileName($folder) -ne 'tinto') { return $false }
        return (Resolve-InstallPath $folder) -eq $physical
    } catch {
        return $false  # not a usable path
    }
}

# The per-user Start menu entry of the notification-area companion.
$shortcut = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\tinto.lnk'

function Initialize-ShellLink {
    if ('TintoInstaller.ShellLink' -as [type]) { return }
    # IShellLinkW, unlike WScript.Shell, keeps paths outside the system code page.
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;

namespace TintoInstaller {
    [ComImport, Guid("000214F9-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IShellLinkW {
        void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder file, int length, IntPtr data, uint flags);
        void GetIDList(out IntPtr list);
        void SetIDList(IntPtr list);
        void GetDescription([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder name, int length);
        void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string name);
        void GetWorkingDirectory([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder directory, int length);
        void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string directory);
        void GetArguments([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder arguments, int length);
        void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string arguments);
        void GetHotkey(out short hotkey);
        void SetHotkey(short hotkey);
        void GetShowCmd(out int command);
        void SetShowCmd(int command);
        void GetIconLocation([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder path, int length, out int icon);
        void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string path, int icon);
        void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string path, uint reserved);
        void Resolve(IntPtr window, uint flags);
        void SetPath([MarshalAs(UnmanagedType.LPWStr)] string file);
    }

    [ComImport, Guid("00021401-0000-0000-C000-000000000046")]
    class ShellLinkObject { }

    public static class ShellLink {
        public static void Create(string shortcut, string target, string directory) {
            var link = (IShellLinkW)new ShellLinkObject();
            link.SetPath(target);
            link.SetWorkingDirectory(directory);
            link.SetDescription("tinto meeting recorder");
            ((IPersistFile)link).Save(shortcut, true);
        }

        public static string Target(string shortcut) {
            var link = (IShellLinkW)new ShellLinkObject();
            ((IPersistFile)link).Load(shortcut, 0);
            var path = new StringBuilder(32768);
            link.GetPath(path, path.Capacity, IntPtr.Zero, 4);  // the stored path, unresolved
            return path.ToString();
        }
    }
}
'@
}

# Removes the shortcut only when it points into this installation, never one of another prefix.
function Remove-StartShortcut([string]$physical) {
    if (-not (Test-Path -LiteralPath $shortcut -PathType Leaf)) { return }
    try {
        Initialize-ShellLink
        $target = [TintoInstaller.ShellLink]::Target($shortcut)
        if ((Test-InsideInstall $target $destination) -or
            ($physical -and $target -and (Test-SameInstallFolder ([IO.Path]::GetDirectoryName($target)) $physical))) {
            Remove-Item -LiteralPath $shortcut -Force
            Write-Output 'install: removed the Start menu shortcut'
        }
    } catch {
        Write-Warning "install: could not remove the Start menu shortcut $shortcut ($($_.Exception.Message))"
    }
}

function New-StartShortcut {
    $tray = Join-Path $destination 'tinto-tray.exe'
    if (-not (Test-Path -LiteralPath $tray -PathType Leaf)) {
        Remove-StartShortcut  # an older package has no tray
        return
    }
    try {
        Initialize-ShellLink
        New-Item -ItemType Directory -Path (Split-Path $shortcut) -Force | Out-Null
        [TintoInstaller.ShellLink]::Create($shortcut, $tray, $destination)
        Write-Output 'install: added the tinto tray to the Start menu'
    } catch {
        Write-Warning "install: could not create the Start menu shortcut ($($_.Exception.Message))"
    }
}

# The user PATH is read and written in the registry: [Environment]::GetEnvironmentVariable expands
# %VAR% entries, and writing that back would freeze them and turn REG_EXPAND_SZ into REG_SZ.
# TINTO_ENV_KEY names another key under HKCU; it exists for the installer test only.
$environmentKey = if ($env:TINTO_ENV_KEY) { $env:TINTO_ENV_KEY } else { 'Environment' }

function Get-UserPath {
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($environmentKey)
    if (-not $key) { return '' }
    try { return [string]$key.GetValue('Path', '', 'DoNotExpandEnvironmentNames') } finally { $key.Close() }
}

function Set-UserPath([string]$value) {
    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($environmentKey)
    try {
        if (-not $value) {
            $key.DeleteValue('Path', $false)
        } else {
            $kind = if ($key.GetValueNames() -contains 'Path') { $key.GetValueKind('Path') } else { 'ExpandString' }
            $key.SetValue('Path', $value, $kind)
        }
    } finally { $key.Close() }
    if ($environmentKey -ne 'Environment') { return }
    # A registry write alone is not announced; without this, new terminals keep the old PATH.
    if (-not ('TintoInstaller.Settings' -as [type])) {
        Add-Type -Namespace TintoInstaller -Name Settings -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)]
public static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr wParam,
    string lParam, uint flags, uint timeout, out IntPtr result);
'@
    }
    $result = [IntPtr]::Zero
    # HWND_BROADCAST, WM_SETTINGCHANGE, SMTO_ABORTIFHUNG
    [void][TintoInstaller.Settings]::SendMessageTimeout([IntPtr]0xffff, 0x1A, [IntPtr]::Zero, 'Environment', 2, 5000, [ref]$result)
}

# Whether a raw PATH entry, possibly written with %VAR%, is the install folder.
function Test-PathEntry([string]$entry) {
    return [Environment]::ExpandEnvironmentVariables($entry) -eq $destination
}

function Remove-UserPath([string]$physical) {
    $entries = @((Get-UserPath) -split ';' | Where-Object { $_ })
    $kept = @($entries | Where-Object {
        -not ((Test-PathEntry $_) -or
            (Test-SameInstallFolder ([Environment]::ExpandEnvironmentVariables($_)) $physical))
    })
    if ($kept.Count -ne $entries.Count) {
        Set-UserPath ($kept -join ';')
        Write-Output "install: removed $destination from the user PATH"
    }
}

if ($Uninstall) {
    Assert-NotRunning
    $physical = Resolve-InstallPath $destination
    if (Test-Path -LiteralPath $destination) {
        Remove-Item -LiteralPath $destination -Recurse -Force
        Write-Output "install: removed $destination"
    } else {
        Write-Output "install: no tinto installation at $destination"
    }
    Remove-UserPath $physical
    Remove-StartShortcut $physical
    Write-Output 'install: done; %USERPROFILE%\.tinto was kept'
    return
}

$githubHeaders = @{ 'User-Agent' = 'tinto-installer' }
if ($env:GITHUB_TOKEN) { $githubHeaders['Authorization'] = "Bearer $env:GITHUB_TOKEN" }

if ($Update) {
    $latest = (Invoke-RestMethod "https://api.github.com/repos/$repo/releases/latest" -Headers $githubHeaders).tag_name
    if ($latest -notmatch '^v[0-9]+\.[0-9]+\.[0-9]+$') { throw 'Invalid or unavailable release version.' }
    if (Test-Path -LiteralPath $exe) {
        $current = (& $exe -v | Select-Object -First 1)
        if ($LASTEXITCODE -eq 0 -and $current -match '^[0-9]+\.[0-9]+\.[0-9]+$') {
            if ([version]$current -ge [version]$latest.TrimStart('v')) {
                Write-Output "install: already up to date ($current)"
                return
            }
            Write-Output "install: updating $current -> $($latest.TrimStart('v'))"
        }
    } else {
        Write-Output "install: tinto is not installed; installing $latest"
    }
    $Version = $latest
}

# A 32-bit PowerShell on 64-bit Windows redirects System32 to SysWOW64; Sysnative bypasses it.
$system = if ($env:PROCESSOR_ARCHITEW6432 -and -not [Environment]::Is64BitProcess) {
    Join-Path $env:WINDIR 'Sysnative'
} else {
    Join-Path $env:WINDIR 'System32'
}
$runtime = @('vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll', 'vcomp140.dll')
$missing = @($runtime | Where-Object { -not (Test-Path (Join-Path $system $_) -PathType Leaf) })
if ($missing.Count) {
    $winget = Get-Command winget.exe -ErrorAction SilentlyContinue
    if (-not $winget) { throw 'Install the Microsoft Visual C++ x64 Redistributable or enable winget.' }
    & $winget.Source install --id 'Microsoft.VCRedist.2015+.x64' --exact --silent --accept-package-agreements --accept-source-agreements
    if ($LASTEXITCODE -ne 0) { throw 'Visual C++ Redistributable installation failed.' }
    foreach ($dll in $missing) {
        if (-not (Test-Path (Join-Path $system $dll) -PathType Leaf)) {
            throw "Required runtime still missing: $dll"
        }
    }
}
if (-not (Test-Path (Join-Path $system 'curl.exe') -PathType Leaf)) {
    throw 'Windows curl.exe is required by tinto init.'
}

Assert-NotRunning
$tmp = Join-Path ([IO.Path]::GetTempPath()) ("tinto-install-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp | Out-Null
try {
    if (-not $Package) {
        if ($Branch) {
            # CI publishes every branch build as a rolling pre-release named branch-<sanitized name>.
            $tag = 'branch-' + ($Branch -replace '[^A-Za-z0-9._-]', '-')
            try {
                $release = Invoke-RestMethod "https://api.github.com/repos/$repo/releases/tags/$tag" -Headers $githubHeaders
            } catch {
                throw "No CI package for branch '$Branch' (release $tag). Push the branch and wait for CI to finish."
            }
            $asset = @($release.assets | Where-Object { $_.name -match '^tinto-v[0-9]+\.[0-9]+\.[0-9]+-windows-x86_64\.zip$' }) |
                Select-Object -First 1
            $sum = @($release.assets | Where-Object { $asset -and $_.name -eq "$($asset.name).sha256" }) | Select-Object -First 1
            if (-not $asset -or -not $sum) { throw "Release $tag has no Windows package with its .sha256 file." }
            if ($release.body) { Write-Output "install: $(($release.body -split "`n" | Select-Object -First 1).Trim())" }
            $name = $asset.name
            $url = $asset.browser_download_url
            $Version = $null
        } else {
            if (-not $Version) {
                $Version = (Invoke-RestMethod "https://api.github.com/repos/$repo/releases/latest" -Headers $githubHeaders).tag_name
            }
            if ($Version -notmatch '^v[0-9]+\.[0-9]+\.[0-9]+$') { throw 'Invalid or unavailable release version.' }
            $name = "tinto-$Version-windows-x86_64.zip"
            $url = "https://github.com/$repo/releases/download/$Version/$name"
        }
        $Package = Join-Path $tmp $name
        Invoke-WebRequest -Uri $url -OutFile $Package -UseBasicParsing
        Invoke-WebRequest -Uri "$url.sha256" -OutFile "$Package.sha256" -UseBasicParsing
    }
    $Package = (Resolve-Path -LiteralPath $Package).Path
    $expected = (Get-Content -LiteralPath "$Package.sha256" -Raw).Trim() -split '\s+' | Select-Object -First 1
    if ($expected -notmatch '^[a-fA-F0-9]{64}$' -or
        (Get-FileHash -LiteralPath $Package -Algorithm SHA256).Hash -ne $expected) {
        throw 'Package checksum did not match.'
    }
    $bundle = Join-Path $tmp 'bundle'
    Expand-Archive -LiteralPath $Package -DestinationPath $bundle
    $candidate = Join-Path $bundle 'tinto.exe'
    $installedVersion = & $candidate -v
    if ($LASTEXITCODE -ne 0 -or ($Version -and "v$installedVersion" -ne $Version)) {
        throw 'The packaged executable did not run or has a different version.'
    }

    # An update replaces the installation: every file of the previous version is removed first
    # (the folder is only used by tinto); %USERPROFILE%\.tinto is never touched.
    if (Test-Path -LiteralPath $destination) {
        Assert-DataOutsideInstall
        Assert-NotRunning
        Remove-Item -LiteralPath $destination -Recurse -Force
        Write-Output 'install: replaced the previous installation'
    }
    New-Item -ItemType Directory -Path $destination -Force | Out-Null
    foreach ($item in Get-ChildItem -LiteralPath $bundle) {
        Copy-Item -LiteralPath $item.FullName -Destination $destination -Recurse -Force
    }
    New-StartShortcut
    # An existing profile belongs to the user (it holds the calibrated picks): an update never
    # rewrites it, and an old-format one is reported by health, never converted.
    if (Test-Path -LiteralPath (Join-Path $dataDir 'profile.json') -PathType Leaf) {
        Write-Output 'install: kept the existing profile; run tinto init to write a new one'
        if (-not $Minimal) {
            & $exe health
            if ($LASTEXITCODE -ne 0) { throw "tinto health reported a problem; fix it and run 'tinto init' to finish the model setup." }
        }
    } elseif ($Minimal) {
        & $exe init -n
        if ($LASTEXITCODE -ne 0) { throw 'tinto init failed.' }
    } else {
        # Redirect stdin to keep automatic setup separate from the terminal menu.
        '' | & $exe init
        if ($LASTEXITCODE -ne 0) { throw 'tinto init failed; rerun it to complete model setup.' }
        & $exe health
        if ($LASTEXITCODE -ne 0) { throw 'tinto health reported incomplete setup.' }
    }
    $userPath = Get-UserPath
    if (-not ($userPath -split ';' | Where-Object { Test-PathEntry $_ })) {
        Set-UserPath ((@($destination, $userPath) | Where-Object { $_ }) -join ';')
    }
    if (($env:Path -split ';') -notcontains $destination) { $env:Path = "$destination;$env:Path" }
    Write-Output "install: tinto $installedVersion installed at $exe"
    Write-Output 'Run tinto --help for examples.'
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force
}
