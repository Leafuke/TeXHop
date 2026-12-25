# Only offline benchmark binaries built from this repository. No clipboard access.
param(
    [string]$Build = 'out/build',
    [string]$Reference,
    [string]$Output = 'out/verify/performance',
    [ValidateRange(1,20)][int]$Batches = 3,
    [ValidateRange(1,100)][int]$Starts = 20
)
$ErrorActionPreference = 'Stop'
$folder = New-Item -ItemType Directory -Path $Output -Force
$current = (Resolve-Path -LiteralPath (Join-Path $Build 'Release/texhop_bench.exe')).Path
$versions = [ordered]@{current=$current}
if ($Reference) { $versions.previous = (Resolve-Path -LiteralPath $Reference).Path }
$raw = Join-Path $folder.FullName 'runs.log'
$summary = Join-Path $folder.FullName 'measurements.csv'
"Offline x64 Release. Batches=$Batches Starts=$Starts" | Set-Content -LiteralPath $raw
$rows = [Collections.Generic.List[object]]::new()
function Invoke-TexHopBenchmark([string]$Label,[string]$Option,[int]$Round) {
    $params = @()
    if ($Option -ne 'direct') { $params = @("--$Option") }
    $exe = $versions[$Label]
    $output = & $exe @params
    $result = $LASTEXITCODE
    @("[$Label $Option $Round]") + $output | Add-Content -LiteralPath $raw
    if ($result) {throw "$Label $Option round $Round failed ($result)"}
    if ($Option -in 'cold','warm','rich','record','pipeline' -and
        !($output -match '^Simulated clipboard: first=')) {throw "Invalid benchmark mode $Option"}
    foreach ($line in $output) {
        $values = @{}
        foreach ($match in [regex]::Matches($line,'(\w+)=([\d.]+)')) {
            $values[$match.Groups[1].Value] = [double]::Parse($match.Groups[2].Value,[Globalization.CultureInfo]::InvariantCulture)
        }
        if ($null -eq $values.p95 -and $null -eq $values.first -and $null -eq $values.warmup_ms) {continue}
        $case = $Option
        if ($values.formulas) { $case = "$Option-$($values.formulas)-$($values.input_bytes)" }
        if ($values.warmup_ms) { $case = 'preparation' }
        $rows.Add([pscustomobject]@{version=$Label;round=$Round;sample=$case;first=$values.first;
            median=$values.median;p95=$values.p95;preparation=$values.warmup_ms;
            private=$values.PrivateBytes;working=$values.WorkingSet;handles=$values.Handles;cpu=$values.CPU_ms})
    }
}
foreach ($round in 1..$Starts) {
    $options = if ($round%2) { 'cold','warm' } else { 'warm','cold' }
    foreach ($option in $options) { Invoke-TexHopBenchmark current $option $round }
}
foreach ($round in 1..$Batches) {
    $labels = @($versions.Keys)
    if ($round%2 -eq 0) { [array]::Reverse($labels) }
    foreach ($option in 'pipeline','rich','record','cases','direct') {
        foreach ($label in $labels) { Invoke-TexHopBenchmark $label $option $round }
    }
}
$rows | Export-Csv -NoTypeInformation -LiteralPath $summary -Encoding utf8
"Recorded $($rows.Count) measurements in $summary"
