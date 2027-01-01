#Requires -Version 7.4
# Only use the synthetic files created by texhop_settings_test --hidden.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Fixtures,[string]$Build)
$ErrorActionPreference = 'Stop'
$root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (-not $Build) { $Build = Join-Path $root 'out/interactive' }
$tool = Join-Path $Build 'Release/texhop_selection_test.exe'
$work = New-Item -ItemType Directory -Path (Join-Path $root ('out/verify/replay-' + [guid]::NewGuid()))
$PSNativeCommandUseErrorActionPreference = $false

function Expand-LocalFixture([string]$Name) {
    $zip = [System.IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath (Join-Path $Fixtures "$Name.zip")).Path)
    $case = New-Item -ItemType Directory -Path (Join-Path $work.FullName $Name)
    try {
        foreach ($entry in $zip.Entries) {
            if ($entry.FullName -notmatch '^cases/case-001/(input\.txt|input\.cfhtml|formats\.json|output\.html|output\.docx|output\.wpp\.zip|manifest\.json|options\.json|expected\.json)$') {continue}
            if ($entry.Length -gt 1MB) {throw 'Unexpected fixture size'}
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry,(Join-Path $case.FullName $entry.Name))
        }
    } finally { $zip.Dispose() }
    return $case.FullName
}

function Assert-ReplayResult([string]$Case,[int]$Code,[string]$Message) {
    $output = & $tool --replay $Case
    if ($LASTEXITCODE -ne $Code -or ($output -join ' ') -notmatch $Message) {
        throw "Unexpected replay result in $Case ($LASTEXITCODE) $output"
    }
    Write-Output "OK $Code $Message"
}

foreach ($name in 'diagnostics','diagnostics-en') {
    Assert-ReplayResult (Expand-LocalFixture $name) 0 'source-mismatch.*conflict=exponent first=2'
}
$raw = Expand-LocalFixture 'raw'
Assert-ReplayResult $raw 0 'WPS editable=1 additional_literal=1 first=2.*output.html: MATCH.*output.docx: MATCH.*output.wpp.zip: MATCH'
Assert-ReplayResult (Expand-LocalFixture 'input-only') 0 'NOT VERIFIED \(omitted\)'
Assert-ReplayResult (Expand-LocalFixture 'partial') 9 'incomplete original input'
Assert-ReplayResult (Expand-LocalFixture 'no-math') 0 'Input decision: no-math'
$unicode = Expand-LocalFixture 'unicode'
Assert-ReplayResult $unicode 0 'Plain candidate: eligible.*Unicode only.*User action: NOT VERIFIED.*output.html: MATCH'
Assert-ReplayResult (Expand-LocalFixture 'rejected') 0 'Plain candidate: none.*output.html: NOT GENERATED'
$options = Join-Path $unicode 'options.json'
$flags = Get-Content -LiteralPath $options -Raw -Encoding utf8 | ConvertFrom-Json
$flags.plain_eligible = $false
$flags | ConvertTo-Json | Set-Content -LiteralPath $options -Encoding utf8
Assert-ReplayResult $unicode 8 'DIFFERENT candidate decision'
$flags | Select-Object -ExcludeProperty plain_eligible |
    ConvertTo-Json | Set-Content -LiteralPath $options -Encoding utf8
Assert-ReplayResult $unicode 1 'INCOMPLETE'
$flags | Select-Object -ExcludeProperty plain_eligible,unicode_only,manual_confirmed |
    ConvertTo-Json | Set-Content -LiteralPath $options -Encoding utf8
Assert-ReplayResult $unicode 0 'Legacy report: candidate eligibility and user confirmation NOT VERIFIED'
$summary = Expand-LocalFixture 'summary-only'
if ((Get-ChildItem -LiteralPath $summary -File).Count -ne 3) {throw 'Unselected attachment in summary'}
Assert-ReplayResult $summary 9 'incomplete original input'

# Change disposable copies only. Preserve the user's input archives.
$expected = Join-Path $raw 'expected.json'
$value = Get-Content -LiteralPath $expected -Raw -Encoding utf8 | ConvertFrom-Json
$value | ConvertTo-Json | Set-Content -LiteralPath $expected -Encoding utf8
Assert-ReplayResult $raw 0 'Conversion fields: MATCH'
$value.first_native = 3
$value | ConvertTo-Json | Set-Content -LiteralPath $expected -Encoding utf8
Assert-ReplayResult $raw 8 'DIFFERENT field: first_native'
$value.first_native = 2
$value | ConvertTo-Json | Set-Content -LiteralPath $expected -Encoding utf8
Add-Content -LiteralPath (Join-Path $raw 'output.html') -Value 'modified'
Assert-ReplayResult $raw 8 'output.html: DIFFERENT'
Rename-Item -LiteralPath (Join-Path $raw 'output.docx') -NewName 'missing.docx'
Assert-ReplayResult $raw 1 'INCOMPLETE'
