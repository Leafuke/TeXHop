#Requires -Version 7.4
# Analyze exactly the project's translation units. Vendor compiler warnings
# come from a separate clean Release build, never from a suppression list.
[CmdletBinding()]
param(
    [string]$Build='out/build',
    [string]$BuildLog,
    [string]$Output='out/verify/analysis'
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$tree=(Resolve-Path -LiteralPath $Build).Path
$cache=Get-Content -LiteralPath (Join-Path $tree 'CMakeCache.txt')
$store=$cache -contains 'TEXHOP_STORE:BOOL=ON'
$vs=(($cache | Select-String '^CMAKE_GENERATOR_INSTANCE:INTERNAL=').Line -split '=',2)[1]
if (!$vs) {throw 'Configure a Visual Studio x64 build first.'}
$baseline=Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $PSScriptRoot 'analysis-baseline.json') | ConvertFrom-Json
$folder=(New-Item -ItemType Directory -Force -Path $Output).FullName
$qjs=Get-ChildItem -LiteralPath (Join-Path $tree 'vendor') -Directory -Filter 'quickjs-*'
if (@($qjs).Count -ne 1) {throw 'Expected a single configured QuickJS source directory.'}
$project=Get-Content -LiteralPath (Join-Path $root 'CMakeLists.txt') -Raw
if ($project -cnotmatch 'project\(TeXHop VERSION ([\d.]+) ') {throw 'Project version missing.'}
$version=$Matches[1]
if ($BuildLog) {
    $BuildLog=(Resolve-Path -LiteralPath $BuildLog).Path
    if (!(Get-Item -LiteralPath $BuildLog).Length) {throw 'The build log is empty.'}
}
& (Join-Path $vs 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$flags=@('/nologo','/std:c++23','/MT','/W4','/analyze:only','/analyze:external-','/external:anglebrackets',
    '/external:W0','/utf-8','/EHsc','/permissive-','/Zc:__cplusplus','/DNDEBUG','/DUNICODE',
    '/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX','/D_WIN32_WINNT=0x0A00','/DWINVER=0x0A00',
    ('/DTEXHOP_VERSION="'+$version+'"'),"/I$root/src","/I$root/resources","/I$root/tests",
    "/external:I$root/third_party/wil/include","/external:I$($qjs.FullName)")
if ($store) { $flags+='/DTEXHOP_STORE=1','/DTEXHOP_STARTUP_TASK=L"TexHopLogin"' }
$sources=@(Get-ChildItem -LiteralPath (Join-Path $root 'src') -Recurse -File -Filter '*.cpp' |
    Where-Object { $store -or $_.Name -ne 'store.cpp' } | Sort-Object FullName | ForEach-Object FullName)
if (!$sources.Count) {throw 'No native sources to analyze.'}
$analysis=Join-Path $folder 'analyze.log'
Push-Location -LiteralPath $folder
try {
    cl.exe @flags @sources *> $analysis
    if ($LASTEXITCODE) {Get-Content -LiteralPath $analysis -Tail 35;throw 'MSVC analysis failed.'}
} finally {Pop-Location}

function Get-TexHopWarnings([string]$Log) {
    # A checkout can itself live beneath src/ or tests/. Strip the most
    # specific known prefix first, including MSBuild progress prefixes.
    $vendorPath=$qjs.FullName.Replace('\','/')+'/'
    $rootPath=$root.Replace('\','/')+'/'
    foreach ($line in Get-Content -LiteralPath $Log) {
        if ($line -notmatch '\b([CD]\d{4,5})\s*:') { continue }
        $code=$Matches[1]
        $path=$line.Substring(0,$line.LastIndexOf($code,[StringComparison]::OrdinalIgnoreCase)+$code.Length).Replace('\','/')+':'
        $vendorAt=$path.IndexOf($vendorPath,[StringComparison]::OrdinalIgnoreCase)
        $rootAt=$path.IndexOf($rootPath,[StringComparison]::OrdinalIgnoreCase)
        if ($vendorAt -ge 0 -and ($rootAt -lt 0 -or $vendorAt -le $rootAt)) {
            $path=$qjs.Name+'/'+$path.Substring($vendorAt+$vendorPath.Length)
        } elseif ($rootAt -ge 0) {
            $path=$path.Substring($rootAt+$rootPath.Length)
        }
        if ($path -match '^(?:.*/)?(quickjs-[^/]+/[^()]+|src/[^()]+|tests/[^()]+)\((\d+)(?:,\d+)?\)\s*:\s*[^:]*\bC\d{4,5}\s*:') {
            "$($Matches[1]):$($Matches[2]) $code"
        } else {
            # Keep unexpected compiler diagnostics visible, including command-line warnings.
            "unclassified $code $line"
        }
    }
}
$native=@(Get-TexHopWarnings $analysis | Sort-Object -Unique)
$vendor=@()
if ($BuildLog) {
    $compile=@(Get-TexHopWarnings $BuildLog | Sort-Object -Unique)
    $vendor=@($compile | Where-Object { $_.StartsWith('quickjs-') })
    $native=@(($native+@($compile | Where-Object { !$_.StartsWith('quickjs-') })) | Sort-Object -Unique)
}
$added=@($native | Where-Object {$_ -cnotin $baseline.native})
$added+=@($vendor | Where-Object {$_ -cnotin $baseline.quickjs})
$summary=[ordered]@{store=$store; analyzed=$sources.Count; native=$native; checkedBuildLog=[bool]$BuildLog;
    quickjs=$vendor; added=$added}
$summary | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $folder 'warnings.json') -Encoding utf8
Write-Output "Analyzed $($sources.Count) C++ files. Native $($native.Count). QuickJS $($vendor.Count). New $($added.Count)."
if ($added.Count) {
    $added | ForEach-Object { Write-Output $_ }
    throw 'Review new diagnostics against tools/analysis-baseline.json.'
}
