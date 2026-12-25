# Generate from the exact files chosen for publication. No installation or submission.
param([string]$Assets = 'out/release', [string]$Output = 'out/winget')
$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'Test-Package.ps1') -Output $Assets
$version = (Get-Item -LiteralPath (Join-Path $Assets 'TeXHop.exe')).VersionInfo.ProductVersion
$zip = Join-Path $Assets "TeXHop-v$version-windows-x64.zip"
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
$folder = New-Item -ItemType Directory -Force -Path (Join-Path $Output "manifests/l/Leafuke/TeXHop/$version")
$templates = Join-Path $PSScriptRoot '../packaging/winget'
foreach ($suffix in '', '.installer', '.locale.en-US', '.locale.zh-CN') {
    $name = "Leafuke.TeXHop$suffix.yaml"
    $template = Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $templates "$name.in")
    $yaml = $template.Replace('@VERSION@',$version).Replace('@SHA256@',$hash)
    [IO.File]::WriteAllText((Join-Path $folder.FullName $name),$yaml)
}
winget validate --manifest $folder.FullName --disable-interactivity
if ($LASTEXITCODE) { throw "WinGet validation failed or emitted warnings ($LASTEXITCODE)" }
"Validated $($folder.FullName)"
