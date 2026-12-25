# Read-only checks for the same three files before and after artifact transfer.
param([string]$Output = 'out/release', [string]$Install)
$ErrorActionPreference = 'Stop'
$project = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../CMakeLists.txt')
if ($project -cnotmatch 'project\(TeXHop VERSION (\d+\.\d+\.\d+) ') { throw 'Missing project version' }
$version = $Matches[1]
$zipName = "TeXHop-v$version-windows-x64.zip"
$expected = 'TeXHop.exe', $zipName
$lines = @(Get-Content -LiteralPath (Join-Path $Output 'SHA256SUMS.txt'))
if ($lines.Count -ne $expected.Count) { throw 'Unexpected checksum count' }
foreach ($file in $expected) {
    $hash = (Get-FileHash -LiteralPath (Join-Path $Output $file) -Algorithm SHA256).Hash.ToLowerInvariant()
    if ("$hash  $file" -cnotin $lines) { throw "Checksum mismatch: $file" }
}
$exe = Get-Item -LiteralPath (Join-Path $Output 'TeXHop.exe')
if ($exe.VersionInfo.ProductVersion -cne $version) { throw 'Stale EXE' }
# A standalone download must carry the same legal texts as the archive.
$image = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($exe.FullName))
foreach ($path in 'LICENSE','PRIVACY.md','PRIVACY.en.md','docs/user/THIRD_PARTY_NOTICES.md') {
    $bytes = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot "../$path"))
    if (!$bytes.Length -or !$image.Contains([Text.Encoding]::Latin1.GetString($bytes))) {
        throw "Missing or outdated embedded document: $path"
    }
}
$files = @('TeXHop.exe','README.md','README.en.md','CHANGELOG.md','CHANGELOG.en.md',
           'THIRD_PARTY_NOTICES.md','LICENSE','PRIVACY.md','PRIVACY.en.md')
if ($Install -and @(Get-ChildItem -LiteralPath $Install -Force).Count -ne $files.Count) {
    throw 'Unexpected install tree'
}
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath (Join-Path $Output $zipName)).Path)
try {
    if ($zip.Entries.Count -ne $files.Count) { throw 'Unexpected ZIP contents' }
    foreach ($file in $files) {
        $entry = $zip.GetEntry($file)
        if (!$entry) { throw "Missing $file" }
        $stream = $entry.Open()
        try { $hash = (Get-FileHash -InputStream $stream).Hash }
        finally { $stream.Dispose() }
        $source = switch ($file) {
            'TeXHop.exe' { $exe.FullName }
            { $_ -in 'LICENSE','PRIVACY.md','PRIVACY.en.md' } { Join-Path $PSScriptRoot "../$file" }
            default { Join-Path $PSScriptRoot "../docs/user/$file" }
        }
        if ($hash -ne (Get-FileHash -LiteralPath $source).Hash) { throw "Unexpected ZIP bytes: $file" }
        if ($Install -and $hash -ne (Get-FileHash -LiteralPath (Join-Path $Install $file)).Hash) {
            throw "Installation differs: $file"
        }
    }
} finally { $zip.Dispose() }
"Verified v$version, both assets, both checksums and $($files.Count) ZIP entries."
