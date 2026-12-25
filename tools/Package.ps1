# Build and test first. This script stages only named, local files.
param([string]$Build = 'out/build', [string]$Output = 'out/release')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$binary = Get-Item -LiteralPath (Join-Path $Build 'Release/TeXHop.exe')
$version = '0.8.0'
if ($binary.VersionInfo.ProductVersion -ne $version) { throw 'Unexpected product version' }
if ($binary.Length -ge 5MB) { throw 'EXE size exceeds the 5 MiB target' }
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$dump = & $vswhere -products '*' -prerelease -find 'VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe' |
    Sort-Object -Descending | Select-Object -First 1
if (!$dump) { throw 'The x64 MSVC dumpbin utility is required' }

$headers = & $dump /headers $binary.FullName | Out-String
if ($headers -notmatch '(?im)^\s*8664\s' -or $headers -notmatch '(?im)^\s*800000\s+size of stack reserve') {
    # Header labels are localized. Read the numeric PE32+ fields as a fallback.
    $bytes = [IO.File]::ReadAllBytes($binary.FullName)
    $pe = [BitConverter]::ToUInt32($bytes,0x3c)
    if ([BitConverter]::ToUInt16($bytes,$pe+4) -ne 0x8664 -or
        [BitConverter]::ToUInt16($bytes,$pe+24) -ne 0x20b -or
        [BitConverter]::ToUInt64($bytes,$pe+24+72) -ne 8MB) { throw 'Wrong PE target or stack size' }
}
$dlls = & $dump /dependents $binary.FullName |
    Where-Object { $_ -match '^\s+[\w.-]+\.dll\s*$' } | ForEach-Object { $_.Trim() }
if ($LASTEXITCODE -or !$dlls) { throw 'Cannot inspect the release imports' }
foreach($dll in $dlls) {
    if ($dll -notmatch '^(?:kernel32|shell32|user32|ole32|bcrypt|xmllite|shlwapi|advapi32|comctl32|comdlg32|gdi32|dwmapi|uxtheme|api-ms-win-core-[\w-]+)\.dll$') {
        throw "Review the dependency before packaging: $dll"
    }
}
"Release dependencies: $($dlls -join ', ')"
$destination = New-Item -ItemType Directory -Path $Output -Force
$name = "TeXHop-v$version-windows-x64"
$package = New-Item -ItemType Directory -Path (Join-Path $destination.FullName $name) -Force
Copy-Item -LiteralPath $binary.FullName -Destination $package.FullName -Force
$docs = 'README.md','README.en.md','CHANGELOG.md','CHANGELOG.en.md','THIRD_PARTY_NOTICES.md'
foreach($file in $docs) {
    $docPath = Join-Path $root "docs/user/$file"
    $docText = Get-Content -LiteralPath $docPath -Raw -Encoding utf8
    foreach ($link in [regex]::Matches($docText, '\]\(([^)#]+\.md)(?:#[^)]*)?\)')) {
        if ($link.Groups[1].Value -cnotin $docs) { throw "Broken offline link in $file" }
    }
    Copy-Item -LiteralPath $docPath -Destination $package.FullName -Force
}
$exe = Join-Path $package.FullName 'TeXHop.exe'
$zip = Join-Path $destination.FullName ($name+'.zip')
$contents = @('TeXHop.exe') + $docs
$paths = $contents | ForEach-Object { Join-Path $package.FullName $_ }
Compress-Archive -LiteralPath $paths -DestinationPath $zip -CompressionLevel Optimal -Force
$sum = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
$zsum = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
$archive = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    if ($archive.Entries.Count -ne $contents.Count) {throw 'Unexpected package entries'}
    foreach ($file in $contents) {
        $item = $archive.GetEntry($file)
        if (!$item) { throw "Missing archive entry $file" }
        $stream = $item.Open()
        try {
            $inZip = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash
            $onDisk = (Get-FileHash -LiteralPath (Join-Path $package.FullName $file) -Algorithm SHA256).Hash
            if ($inZip -ne $onDisk) { throw "Corrupt archive entry $file" }
        } finally { $stream.Dispose() }
    }
} finally { $archive.Dispose() }
foreach ($manifest in 'SHA256SUMS.txt',"SHA256SUMS-v$version.txt") {
    @("$sum  $name/TeXHop.exe", "$zsum  $name.zip") | Set-Content -LiteralPath (Join-Path $destination.FullName $manifest) -Encoding ascii
}
"Verified $zip"
"EXE SHA-256 $sum"
"ZIP SHA-256 $zsum"
