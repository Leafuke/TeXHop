# Only run on a disposable Windows runner. Never change a developer's WinGet settings.
param(
    [Parameter(Mandatory)][version]$Version,
    [Parameter(Mandatory)][version]$Previous,
    [Parameter(Mandatory)][string]$Source
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or !$IsWindows -or $Previous -ge $Version) {
    throw 'Expected a hosted Windows runner and an older community package'
}
$settings = Join-Path $env:LOCALAPPDATA TeXHop
if ((Test-Path $settings) -or (Get-Command texhop.exe -ErrorAction SilentlyContinue) -or
    (Get-Process TeXHop -ErrorAction SilentlyContinue)) { throw 'Expected a clean VM' }

# Windows Server images may ship WinGet 1.11, which rejects our schema headers.
if (!(Get-Command winget.exe -ErrorAction SilentlyContinue) -or
    [version]((winget --version).TrimStart('v')) -lt [version]'1.30.320') {
    $base = 'https://github.com/microsoft/winget-cli/releases/download/v1.30.320'
    $package = 'Microsoft.DesktopAppInstaller_8wekyb3d8bbwe.msixbundle'
    Invoke-WebRequest "$base/$package" -OutFile $package
    Invoke-WebRequest "$base/DesktopAppInstaller_Dependencies.zip" -OutFile deps.zip
    if ((Get-FileHash $package).Hash -ne 'b2e5161a4e767b18965712a709ddb1b9c01e277a315deb0e125637fa2e627a3c' -or
        (Get-FileHash deps.zip).Hash -ne '30201a7a84d2204ec2f22729794f86f726cde5c6f33437d1e54a2bc113b500a0') {
        throw 'App Installer or dependency hash mismatch'
    }
    Expand-Archive deps.zip deps
    $deps = Get-ChildItem deps/x64 -File -Recurse | Where-Object Extension -in '.appx','.msix'
    Add-AppxPackage -Path (Resolve-Path $package).Path -DependencyPath $deps.FullName
}
[Environment]::OSVersion.VersionString
winget --version
$assets = (Resolve-Path out/download-check).Path
& "$Source/tools/New-WinGetManifest.ps1" -Assets $assets -Output out/winget
$manifest = (Resolve-Path "out/winget/manifests/l/Leafuke/TeXHop/$Version").Path
$env:PATH = "$env:LOCALAPPDATA\Microsoft\WinGet\Links;$env:PATH"

# Close the hidden tray window through its normal exit handler and only for our own PID.
Add-Type -Name Tray -Namespace Verify -MemberDefinition @'
[DllImport("user32.dll", CharSet=CharSet.Unicode)]
public static extern IntPtr FindWindow(string className, IntPtr title);
[DllImport("user32.dll")]
public static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
[DllImport("user32.dll")]
public static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
'@
function Test-Launch([string]$Command) {
    $start = [Diagnostics.ProcessStartInfo]::new($Command)
    $start.UseShellExecute = $false
    $start.WindowStyle = 'Hidden'
    $process = [Diagnostics.Process]::Start($start)
    try {
        for ($attempt = 0; $attempt -lt 20; $attempt++) {
            if ($process.WaitForExit(500)) { throw "Early exit $($process.ExitCode)" }
            $window = [Verify.Tray]::FindWindow('TeXHop.Tray', [IntPtr]::Zero)
            [uint32]$owner = 0
            [void][Verify.Tray]::GetWindowThreadProcessId($window, [ref]$owner)
            if ($owner -eq $process.Id) { break }
        }
        if ($owner -ne $process.Id) { throw "Missing tray window for $($process.Id), found $owner" }
        if (![Verify.Tray]::PostMessage($window, 0x10, 0, 0) -or !$process.WaitForExit(10000) -or $process.ExitCode) {
            throw 'Unclean tray exit'
        }
        Write-Host 'Verified alias launch, tray window and normal exit'
    } finally {
        if (!$process.HasExited) { $process.Kill() }
        $process.Dispose()
    }
}

function Test-Installed([version]$Expected) {
    $command = (Get-Command texhop.exe -ErrorAction Stop).Source
    $file = Get-Item -LiteralPath $command
    if ($file.LinkType) { $file = $file.ResolveLinkTarget($true) }
    if ($file.VersionInfo.ProductVersion -cne "$Expected") { throw "Expected $Expected at $file" }
    Write-Host "Verified $Expected at $file via $command"
    if ($Expected -eq $Version) {
        # WinGet owns this directory and can add tracking files beside the payload.
        $zip = [IO.Compression.ZipFile]::OpenRead("$assets/TeXHop-v$Version-windows-x64.zip")
        try {
            $unexpected = Get-ChildItem -LiteralPath $file.DirectoryName -Force -Name |
                Where-Object { $_ -notin $zip.Entries.FullName -and $_ -notlike 'Leafuke.TeXHop_*.db' }
            if ($unexpected) { throw "Unexpected installation files: $unexpected" }
            foreach ($entry in $zip.Entries) {
                $stream = $entry.Open()
                try { $hash = (Get-FileHash -InputStream $stream).Hash }
                finally { $stream.Dispose() }
                $path = Join-Path $file.DirectoryName $entry.FullName
                if ((Get-FileHash -LiteralPath $path).Hash -ne $hash) { throw "Installed file differs: $path" }
            }
            Write-Host "Verified all $($zip.Entries.Count) installed files against the published ZIP"
        } finally { $zip.Dispose() }
    }
    Test-Launch $command
    return $file.FullName
}

function Uninstall-TestPackage([string]$Path) {
    $command = (Get-Command texhop.exe).Source
    # A local manifest may be registered under the display name only.
    $PSNativeCommandUseErrorActionPreference = $false
    winget uninstall --id Leafuke.TeXHop --exact --source winget --disable-interactivity
    if ($LASTEXITCODE -and (Test-Path $Path)) {
        winget uninstall --name TeXHop --exact --source winget --disable-interactivity
    }
    if ($LASTEXITCODE -or (Test-Path $Path) -or (Test-Path $command) -or (Get-Item $command -Force -ErrorAction SilentlyContinue)) {
        throw 'Failed to remove installed executable or alias'
    }
    Write-Host 'Verified removal of the executable and alias'
}

winget settings --enable LocalManifestFiles
try {
    Write-Host "Clean install $Version"
    winget install --manifest $manifest --scope user --disable-interactivity
    $installed = Test-Installed $Version
    Test-Launch (Get-Command texhop.exe).Source
    Uninstall-TestPackage $installed

    Write-Host "Check the live community package $Previous"
    winget install --id Leafuke.TeXHop --exact --source winget --version "$Previous" --scope user --accept-source-agreements --disable-interactivity
    $community = Test-Installed $Previous
    $baselineHash = (Get-FileHash -LiteralPath $community).Hash
    Uninstall-TestPackage $community

    # WinGet keys portable packages by source. Keep both sides of the upgrade in
    # the local-manifest source and verify the baseline against the public install.
    Write-Host "Same-source upgrade $Previous -> $Version"
    $baseline = New-Item -ItemType Directory -Path out/baseline
    $root = "https://raw.githubusercontent.com/microsoft/winget-pkgs/master/manifests/l/Leafuke/TeXHop/$Previous"
    foreach ($suffix in '', '.installer', '.locale.en-US', '.locale.zh-CN') {
        $name = "Leafuke.TeXHop$suffix.yaml"
        Invoke-WebRequest "$root/$name" -OutFile "$baseline/$name"
    }
    winget install --manifest $baseline.FullName --scope user --disable-interactivity
    New-Item -ItemType Directory -Force -Path $settings | Out-Null
    $language = Join-Path $settings language.v1
    [IO.File]::WriteAllText($language, 'zh-CN')
    $old = Test-Installed $Previous
    if ((Get-FileHash -LiteralPath $old).Hash -ne $baselineHash) { throw 'Unexpected baseline executable' }
    # WinGet 1.30 resolves local portable IDs against *DefaultSource only when
    # multiple sources are implicit. Use the two Microsoft community indexes
    # on this disposable VM to avoid prompting for unrelated Store agreements.
    winget source edit --name msstore --explicit true
    winget source edit --name winget-font --explicit false
    winget source list
    winget upgrade --manifest $manifest --disable-interactivity
    $upgraded = Test-Installed $Version
    if ($old -ne $upgraded -or [IO.File]::ReadAllText($language) -cne 'zh-CN') {
        throw 'Changed install location or language preference'
    }
    Write-Host "Verified $Previous -> $Version and retained language preference"
    Uninstall-TestPackage $upgraded
} finally {
    winget settings --disable LocalManifestFiles
}
