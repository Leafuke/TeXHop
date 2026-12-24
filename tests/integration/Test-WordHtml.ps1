# Optional file-import check, separate from the interactive paste matrix.
# Run with PowerShell 7.4+ and an installed desktop Word. Never opens user files.
param([string]$Build = 'out/interactive/Release')
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSVersion -lt [version]'7.4') { throw 'Use PowerShell 7.4+ for byte-exact redirection.' }
if (Get-Process -Name WINWORD -ErrorAction SilentlyContinue) { throw 'Word is already running. Skipping this isolated test.' }

$exe = (Resolve-Path -LiteralPath (Join-Path $Build 'texhop_office_probe.exe')).Path
$folder = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('TeXHop-Word-' + [guid]::NewGuid().ToString('N')))
$html = Join-Path $folder.FullName 'fixture.html'
$docx = Join-Path $folder.FullName 'roundtrip.docx'
$word = $null
$doc = $null
function Test-FormulaEditing($document) {
    $eq = $document.OMaths.Item(1)
    $fraction = $null
    for ($i = 1; $i -le $eq.Functions.Count; ++$i) {
        $f = $eq.Functions.Item($i)
        if ($f.Type -eq 7) { $fraction = $f.Frac; break }
    }
    if (!$fraction) { throw 'First fraction missing' }
    $before = $fraction.Den.Range.Text
    $position = $fraction.Den.Range.End - 1
    $point = $document.Range($position, $position)
    $point.InsertBefore('2')
    $after = $fraction.Den.Range.Text
    if ($after -ne $before.Insert($before.Length - 1, '2')) { throw 'Editing denominator failed' }
    if (!$document.Undo(1) -or $fraction.Den.Range.Text -ne $before) { throw 'Undo failed' }
}
try {
    & $exe --html base > $html
    if ($LASTEXITCODE -ne 0) { throw 'Fixture export failed' }
    $word = New-Object -ComObject Word.Application
    if ($word.Documents.Count -ne 0) { $word = $null; throw 'Unexpected nonempty Word instance' }
    $word.Visible = $false
    $word.DisplayAlerts = 0
    $word.AutomationSecurity = 3
    $doc = $word.Documents.Open($html, $false, $false, $false)
    $xml = $doc.Content.WordOpenXML
    $report = [ordered]@{
        Word = $word.Version + ' build ' + $word.Build
        Method = 'HTML file import, no system clipboard'
        Equations = $doc.OMaths.Count
        Fractions = ([regex]::Matches($xml, '<m:f(?:\s|>)')).Count
        Radicals = ([regex]::Matches($xml, '<m:rad(?:\s|>)')).Count
        Boxes = ([regex]::Matches($xml, '<m:borderBox(?:\s|>)')).Count
        Images = $doc.InlineShapes.Count + $doc.Shapes.Count
        Chinese = $doc.Content.Text.Contains('安培力积分给出的精确解')
        EditedAndUndone = $false
        ReopenedEquations = 0
        EditedAfterReopen = $false
    }
    if ($report.Equations -ne 6 -or $report.Fractions -ne 3 -or $report.Images -ne 0 -or !$report.Chinese) {
        throw 'Unexpected Word structure'
    }
    Test-FormulaEditing $doc
    $report.EditedAndUndone = $true
    $doc.SaveAs2($docx, 16, $false, '', $false)
    $doc.Close(0)
    $doc = $null
    $doc = $word.Documents.Open($docx, $false, $false, $false)
    $report.ReopenedEquations = $doc.OMaths.Count
    if ($report.ReopenedEquations -ne 6) { throw 'Roundtrip count mismatch' }
    Test-FormulaEditing $doc
    $report.EditedAfterReopen = $true
} finally {
    if ($report) { $report | ConvertTo-Json }
    if ($doc) { $doc.Close(0) }
    if ($word) { $word.Quit(0) }
    foreach ($file in @($html, $docx)) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    if (!(Get-ChildItem -LiteralPath $folder.FullName -Force)) { Remove-Item -LiteralPath $folder.FullName }
}
