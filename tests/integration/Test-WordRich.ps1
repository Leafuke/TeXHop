# Requires desktop Word and no open Word instance. File import is the default.
# -Live additionally requires the disposable TeXHop-QA-030 clipboard marker.
param([string]$Build = 'out/interactive/Release', [switch]$Live)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSVersion -lt [version]'7.4') { throw 'PowerShell 7.4+ required' }
if (Get-Process WINWORD -ErrorAction SilentlyContinue) {throw 'Word already running'}
if ($Live -and (Get-Process TeXHop -ErrorAction SilentlyContinue)) {throw 'Stop clipboard converters before this test'}
$probe = (Resolve-Path (Join-Path $Build 'texhop_office_probe.exe')).Path
if ($Live) {
    $publisher=(Resolve-Path (Join-Path $Build 'texhop_live_test.exe')).Path
    Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
public static class TeXHopWordQA {
    [DllImport("user32.dll")] public static extern uint GetClipboardSequenceNumber();
}
'@
}
$folder = Join-Path ([IO.Path]::GetTempPath()) ('TeXHop-Rich-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $folder | Out-Null
function Invoke-FixturePaste($doc, $fixture) {
    $log = Join-Path $folder 'ready.txt'
    $err = Join-Path $folder 'err.txt'
    $proc = Start-Process -FilePath $publisher -WindowStyle Hidden -PassThru -ArgumentList '--qa-marker',"--$fixture" -RedirectStandardOutput $log -RedirectStandardError $err
    try {
        $time=[Diagnostics.Stopwatch]::StartNew()
        do {
            if ($proc.HasExited -or $time.Elapsed.TotalSeconds -gt 12) {
                throw ("No controlled test publication. " + (Get-Content -Raw $err) + (Get-Content -Raw $log))
            }
            Start-Sleep -Milliseconds 50
            $ready = Get-Content -Raw $log
        } until ($ready -match 'READY pid=(\d+) seq=(\d+)')
        $range = $doc.Range(0,0)
        if ($proc.Id -ne $Matches[1] -or [TeXHopWordQA]::GetClipboardSequenceNumber() -ne [uint32]$Matches[2]) {
            throw 'Clipboard changed before paste'
        }
        $range.Paste()
    } finally {
        if (!$proc.HasExited) {
            $event=[Threading.EventWaitHandle]::OpenExisting("Local\TeXHop.QA.Done.$($proc.Id)")
            [void]$event.Set()
            $event.Dispose()
        }
        if (!$proc.WaitForExit(8000) -or $proc.ExitCode -ne 0) {throw 'Clipboard owner changed or restore failed'}
        $proc.Dispose()
    }
}
function Find-TextRange($doc, [string]$needle) {
    $range=$doc.Content.Duplicate
    if (!$range.Find.Execute($needle,$false,$false,$false,$false,$false,$true,0,$false)) {
        throw "Missing fixture text $needle"
    }
    return $range
}
# Word's range caret can sit before the operator's spacing. Read the glyphs
# from this fixture's first three equals signs in the actual typeset page.
function Test-Alignment($doc) {
    $file=Join-Path $folder ('align-'+[guid]::NewGuid().ToString('N')+'.xps')
    $doc.ExportAsFixedFormat($file,18)
    $zip=[IO.Compression.ZipFile]::OpenRead($file)
    try {
        $xml=[Xml.XmlDocument]::new()
        $xml.XmlResolver=$null
        $stream=$zip.GetEntry('Documents/1/Pages/1.fpage').Open()
        try { $xml.Load($stream) } finally { $stream.Dispose() }
        $signs=@($xml.SelectNodes("//*[local-name()='Glyphs' and @UnicodeString='=']") | Select-Object -First 3)
        if ($signs.Count -ne 3) {throw 'XPS alignment not measurable'}
        $values=@($signs | ForEach-Object {[double]::Parse($_.OriginX,[cultureinfo]::InvariantCulture)})
        $bounds=$values | Measure-Object -Minimum -Maximum
        if ($bounds.Maximum - $bounds.Minimum -gt 0.2) {throw 'Equals signs misaligned'}
        "XPS equals signs: $($values -join ', ')"
    } finally { $zip.Dispose() }
}
function Test-RichContent($doc,[string]$fixture,[string]$stage) {
    $complex=$fixture -in 'complex','complex-rich'
    $report=[ordered]@{Sample=$fixture;Stage=$stage;Equations=$doc.OMaths.Count;Images=$doc.Shapes.Count+$doc.InlineShapes.Count}
    if ($fixture -in 'lecture','lecture-text','reference') {
        $intro=Find-TextRange $doc '因此，'
        $report.IntroBold=$intro.Font.Bold
        $report.BeforeL=(Find-TextRange $doc '只有与边界').Font.Bold
        $report.AfterL=(Find-TextRange $doc '存在净连环').Font.Bold
        $report.EndBold=(Find-TextRange $doc '总电流有贡献').Font.Bold
        $report.Heading=(Find-TextRange $doc '计算与一小段边界连环的电流').ParagraphFormat.OutlineLevel
        $report.IntroList=$intro.ListFormat.ListType
        $report.Bullet=(Find-TextRange $doc '与曲面边界连环').ListFormat.ListType
    }
    if ($fixture -eq 'grouping') {
        [xml]$xml=$doc.Content.WordOpenXML
        $ns=[Xml.XmlNamespaceManager]::new($xml.NameTable)
        $ns.AddNamespace('m','http://schemas.openxmlformats.org/officeDocument/2006/math')
        $equations=$xml.SelectNodes('//m:oMath',$ns)
        if ($equations.Count -ne 3 -or $report.Images -ne 0) {throw 'Missing grouped equations'}
        $report.Subscript=$equations[0].SelectSingleNode('.//m:sSub/m:sub',$ns).InnerText
        $report.Coordinates=@($equations[1].SelectNodes('.//m:d',$ns) | ForEach-Object {
            ($_.SelectNodes('m:e',$ns) | ForEach-Object { $_.InnerText.Replace('−','-') }) -join ','
        })
        $operand=$equations[2].SelectSingleNode('.//m:nary/m:e/m:d',$ns)
        if ($report.Subscript -cne 'max' -or
            ($report.Coordinates -join '|') -cne 'p,q,r|p,-q,-r|-p,q,-r|-p,-q,r' -or
            !$operand -or $operand.SelectSingleNode('m:dPr/m:begChr[@m:val=""]|m:dPr/m:endChr[@m:val=""]',$ns) -or
            !$operand.SelectSingleNode('m:e//m:groupChr',$ns) -or !$operand.InnerText.Contains('不含') -or
            $operand.InnerText.Contains('dt') -or !$equations[2].InnerText.EndsWith('dt')) {
            throw 'Incorrect subscript, coordinate slots or integral operand'
        }
    }
    if ($complex) {
        [xml]$xml=$doc.Content.WordOpenXML
        $ns=[Xml.XmlNamespaceManager]::new($xml.NameTable)
        $ns.AddNamespace('m','http://schemas.openxmlformats.org/officeDocument/2006/math')
        $equations=$xml.SelectNodes('//m:oMath',$ns)
        if ($equations.Count -eq 6) {
            $report.AlignedRows=@($equations[0].SelectNodes('.//m:eqArr/m:e',$ns) | ForEach-Object { $_.InnerText })
            $report.Matrix=@($equations[1].SelectNodes('.//m:mr/m:e',$ns) | ForEach-Object { $_.InnerText })
            $report.CasesRows=@($equations[2].SelectNodes('.//m:eqArr/m:e',$ns) | ForEach-Object { $_.InnerText })
            $report.LeftBrace=$equations[2].SelectNodes('.//m:dPr/m:begChr[@m:val="{"]',$ns).Count
            $report.NoRightBrace=$equations[2].SelectNodes('.//m:dPr/m:endChr[@m:val=""]',$ns).Count
            $report.Integral=$equations[3].InnerText
            $report.Scripts=$equations[3].SelectNodes('.//m:sSubSup|.//m:nary',$ns).Count
            $report.Vector=$equations[3].SelectNodes('.//m:acc',$ns).Count
            $report.RootFraction=$equations[4].SelectNodes('.//m:rad//m:f',$ns).Count
            $report.NestedMatrices=$equations[5].SelectNodes('.//m:m',$ns).Count
        }
    }
    if ($complex -and $doc.OMaths.Count -eq 6) {
        Test-Alignment $doc
    }
    $report | ConvertTo-Json -Compress -Depth 4
    if ($fixture -eq 'lecture' -and ($report.Equations -ne 3 -or $report.IntroBold -ne 0 -or
        $report.BeforeL -ne -1 -or $report.AfterL -ne -1 -or $report.EndBold -ne -1 -or
        $report.IntroList -ne 0 -or $report.Bullet -eq 0 -or $report.Heading -ne 3)) { throw 'Lecture structure mismatch' }
    if ($complex -and ($report.Equations -ne 6 -or $report.Images -ne 0 -or
        ($report.AlignedRows -join ',') -cne 'long&=a2,&=b,z&=x+1' -or
        ($report.CasesRows -join ',') -cne 'x2&x>0,0&x=0,-x&否则' -or $report.Integral -cne '01F⋅dS' -or
        !$report.RootFraction -or !$report.Scripts -or !$report.Vector -or
        ($report.Matrix -join ',') -ne '1,,3,,5,6,7,8,' -or $report.CasesRows.Count -ne 3 -or
        !$report.LeftBrace -or !$report.NoRightBrace -or !$report.NestedMatrices)) { throw 'Complex structure mismatch' }
    if ($complex -or $fixture -in 'lecture','grouping') {
        $indices = if ($complex) {1..6} elseif ($fixture -eq 'grouping') {1..3} else {2}
        foreach ($which in $indices) {
            $eq=$doc.OMaths.Item($which)
            $before=$eq.Range.Text
            $point=$eq.Range.Start+1
            $doc.Range($point,$point).InsertBefore('2')
            if ($complex -and $which -eq 1) {Test-Alignment $doc}
            if ($doc.OMaths.Item($which).Range.Text -eq $before -or !$doc.Undo(1) -or
                $doc.OMaths.Item($which).Range.Text -ne $before) {
                throw "Editing or undo failed at equation $which"
            }
        }
        "Edited and undone at equations $indices."
        if ($complex) {
            $matrix=$doc.OMaths.Item(2).Functions.Item(1).Delim.E.Item(1).Functions.Item(1).Mat
            $empty=$matrix.Cell(1,2).Range
            $beforeCell=$empty.Text
            $empty.InsertBefore('9')
            if (!$matrix.Cell(1,2).Range.Text.Contains('9') -or !$doc.Undo(1)) {throw 'Matrix cell edit failed'}
            $matrix=$doc.OMaths.Item(2).Functions.Item(1).Delim.E.Item(1).Functions.Item(1).Mat
            if ($matrix.Cell(1,2).Range.Text -ne $beforeCell) {throw 'Matrix cell undo failed'}
            'Blank matrix cell edited and undone.'
        }
    }
}
$w=$null
$d=$null
try {
    $w=New-Object -ComObject Word.Application
    if ($w.Documents.Count) { $w=$null; throw 'Word in use' }
    $w.Visible=$false
    $w.DisplayAlerts=0
    $w.AutomationSecurity=3
    "Word $($w.Version) build $($w.Build)"
    $samples = if ($Live) { 'reference','lecture','complex','complex-rich' } else { 'lecture-text','lecture','complex','complex-rich','mixed','grouping' }
    foreach($name in $samples) {
        if ($Live) {
            $d=$w.Documents.Add()
            Invoke-FixturePaste $d $name
        } else {
            $html=Join-Path $folder "$name.html"
            & $probe --html $name > $html
            if ($LASTEXITCODE) {throw "Export failed $name"}
            $d=$w.Documents.Open($html,$false,$false,$false)
        }
        Test-RichContent $d $name $(if($Live){'Paste'}else{'HTML'})
        if ($name -in 'lecture','complex','complex-rich','grouping') {
            $docx=Join-Path $folder "$name.docx"
            $d.SaveAs2($docx,16,$false,'',$false)
            $d.Close(0)
            $d=$null
            $d=$w.Documents.Open($docx,$false,$false,$false)
            Test-RichContent $d $name 'Reopen'
        }
        $d.Close(0)
        $d=$null
    }
} finally {
    if ($d) { $d.Close(0) }
    if ($w) { $w.Quit(0) }
    foreach ($item in (Get-ChildItem -LiteralPath $folder -File)) {Remove-Item -LiteralPath $item.FullName}
    if (!(Get-ChildItem -LiteralPath $folder -Force)) {Remove-Item -LiteralPath $folder}
}
