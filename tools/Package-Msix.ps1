# Build a Store submission from a dedicated Release tree. Keep test signing separate.
param([string]$Build='out/msix-build', [string]$Output='out/msix', [string]$SdkBin)
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (!$SdkBin) {
    $kits=(Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
    $SdkBin=Get-ChildItem (Join-Path $kits 'bin') -Directory |
        Where-Object {
            $_.Name -match '^10\.0\.\d+\.\d+$' -and
                (Test-Path -LiteralPath (Join-Path $_.FullName 'x64/makeappx.exe') -PathType Leaf) -and
                (Test-Path -LiteralPath (Join-Path $_.FullName 'x64/makepri.exe') -PathType Leaf)
        } |
        Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1 |
        ForEach-Object { Join-Path $_.FullName 'x64' }
}
if (!$SdkBin) { throw 'Windows SDK not found.' }
foreach ($tool in 'makeappx.exe','makepri.exe') {
    if (!(Test-Path -LiteralPath (Join-Path $SdkBin $tool) -PathType Leaf)) { throw "Missing SDK tool $tool" }
}
$cache=Get-Content -Raw -LiteralPath (Join-Path $Build 'CMakeCache.txt')
if ($cache -notmatch '(?m)^TEXHOP_STORE:BOOL=ON\s*$') { throw 'Build with -DTEXHOP_STORE=ON first.' }
$exe=Get-Item -LiteralPath (Join-Path $Build 'Release/TeXHop.exe')
$version=[version]$exe.VersionInfo.ProductVersion
$project=Get-Content -Raw -LiteralPath (Join-Path $root 'CMakeLists.txt')
if ($project -cnotmatch 'project\(TeXHop VERSION ([\d.]+) ' -or $Matches[1] -cne $version.ToString()) {
    throw 'Mismatched program version.'
}
if ($version.Major -ge 65535 -or $version.Minor -gt 65535 -or $version.Build -gt 65535) {
    throw 'Project version exceeds the Store package version range.'
}
$packageVersion=[version]::new(($version.Major+1),$version.Minor,$version.Build,0)
$out=New-Item -ItemType Directory -Force -Path $Output
$work=New-Item -ItemType Directory -Path (Join-Path $out.FullName ('stage-'+[guid]::NewGuid()))
$payload=New-Item -ItemType Directory -Path (Join-Path $work.FullName 'payload')
$assets=New-Item -ItemType Directory -Path (Join-Path $payload.FullName 'Assets')
$template=Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $root 'packaging/msix/AppxManifest.xml.in')
$manifest=Join-Path $payload.FullName 'AppxManifest.xml'
$template.Replace('@VERSION@',$packageVersion.ToString()) | Set-Content -LiteralPath $manifest -Encoding utf8
& (Join-Path $PSScriptRoot 'New-Icons.ps1') -MsixAssets $assets.FullName
Move-Item -LiteralPath (Join-Path $assets.FullName 'AppIcon.png') -Destination $work.FullName
$config=Join-Path $work.FullName 'priconfig.xml'
$makepri=Join-Path $SdkBin 'makepri.exe'
& $makepri createconfig /cf $config /dq en-US /pv 10.0.0 /o | Out-Null
if ($LASTEXITCODE) {throw 'MakePRI configuration failed.'}
# A single MSIX contains both languages, with no satellite packages.
[xml]$xml=Get-Content -LiteralPath $config -Raw
$null=$xml.resources.RemoveChild($xml.resources.packaging)
$xml.Save($config)
$strings=New-Item -ItemType Directory -Path (Join-Path $work.FullName 'resources')
Copy-Item -LiteralPath (Join-Path $root 'packaging/msix/Strings') -Destination $strings.FullName -Recurse
$pri=Join-Path $payload.FullName 'resources.pri'
& $makepri new /pr $strings.FullName /cf $config /mn $manifest /of $pri /o | Out-Null
if ($LASTEXITCODE -or !(Test-Path -LiteralPath $pri)) {throw 'MakePRI indexing failed.'}
Copy-Item -LiteralPath $exe.FullName -Destination $payload.FullName
$name="TexHop-$packageVersion-x64.msix"
$package=Join-Path $work.FullName $name
& (Join-Path $SdkBin 'makeappx.exe') pack /d $payload.FullName /p $package /h SHA256 /no
if ($LASTEXITCODE) {throw 'MakeAppx validation failed.'}
& (Join-Path $PSScriptRoot 'Test-Msix.ps1') -Package $package -Payload $payload.FullName -MakePri $makepri -Executable $exe.FullName
Copy-Item -LiteralPath $package,(Join-Path $work.FullName 'AppIcon.png') -Destination $out.FullName -Force
Get-FileHash -LiteralPath (Join-Path $out.FullName $name)
