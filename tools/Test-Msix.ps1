#Requires -Version 7.4
# Runs only on the unsigned output of Package-Msix.ps1, before it is staged.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$Payload,
    [Parameter(Mandatory)][string]$MakePri,
    [Parameter(Mandatory)][string]$Executable
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$work=Split-Path -Parent $Payload
$files='TeXHop.exe','resources.pri','AppxManifest.xml','Assets/StoreLogo.png',
       'Assets/Square150x150Logo.png','Assets/Square44x44Logo.png'
$zip=[IO.Compression.ZipFile]::OpenRead($Package)
try {
    $expected=$files+'AppxBlockMap.xml'+'[Content_Types].xml'
    if ($zip.Entries.Count -ne $expected.Count -or
        (Compare-Object -ReferenceObject $expected -DifferenceObject $zip.Entries.FullName -CaseSensitive)) {
        throw 'Unexpected, duplicate or missing entry in the unsigned package.'
    }
    foreach ($path in $files) {
        $stream=$zip.GetEntry($path).Open()
        try { $hash=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
        finally { $stream.Dispose() }
        $source=if ($path -ceq 'TeXHop.exe') {$Executable} else {Join-Path $Payload $path}
        if ($hash -cne (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash) {
            throw "Unexpected package content for $path"
        }
    }
} finally { $zip.Dispose() }

[xml]$manifest=Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $Payload 'AppxManifest.xml')
$ns=[Xml.XmlNamespaceManager]::new($manifest.NameTable)
$ns.AddNamespace('f','http://schemas.microsoft.com/appx/manifest/foundation/windows10')
$ns.AddNamespace('d','http://schemas.microsoft.com/appx/manifest/desktop/windows10')
$ns.AddNamespace('u','http://schemas.microsoft.com/appx/manifest/uap/windows10')
$ns.AddNamespace('v10','http://schemas.microsoft.com/appx/manifest/uap/windows10/10')
$ns.AddNamespace('r','http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities')
function Get-TexHopManifestNode([string]$Path) {
    $nodes=$manifest.SelectNodes($Path,$ns)
    if ($nodes.Count -ne 1) { throw "Expected one $Path" }
    return $nodes[0]
}
$identity=Get-TexHopManifestNode '/f:Package/f:Identity'
$version=[version](Get-Item -LiteralPath $Executable).VersionInfo.ProductVersion
$wanted=[version]::new($version.Major+1,$version.Minor,$version.Build,0)
if ($identity.Name -cne 'Leafuke.TexHop' -or $identity.ProcessorArchitecture -cne 'x64' -or
    $identity.Publisher -cne 'CN=ED2D4126-34BC-411D-8CD7-C15336441263' -or
    $identity.Version -cne $wanted.ToString() -or $wanted.Major -gt 65535 -or
    $wanted.Minor -gt 65535 -or $wanted.Build -gt 65535) { throw 'Invalid identity or package version.' }
$app=Get-TexHopManifestNode '/f:Package/f:Applications/f:Application'
$extension=Get-TexHopManifestNode '//f:Extensions/*'
$startup=Get-TexHopManifestNode '//d:Extension/d:StartupTask'
if ($app.Id -cne 'TexHop' -or $app.Executable -cne 'TeXHop.exe' -or
    $app.EntryPoint -cne 'Windows.FullTrustApplication' -or
    $extension.NamespaceURI -cne $ns.LookupNamespace('d') -or
    $extension.Executable -cne $app.Executable -or $extension.EntryPoint -cne $app.EntryPoint -or
    $extension.Category -cne 'windows.startupTask' -or
    $extension.GetAttribute('Parameters',$ns.LookupNamespace('v10')) -cne '--quiet' -or
    $startup.TaskId -cne 'TexHopLogin' -or $startup.Enabled -cne 'false') {
    throw 'Unexpected sign-in behavior or application entry point.'
}
$capability=Get-TexHopManifestNode '/f:Package/f:Capabilities/*'
if ($capability.NamespaceURI -cne $ns.LookupNamespace('r') -or $capability.Name -cne 'runFullTrust') {
    throw 'Unexpected Store capabilities.'
}
$visual=Get-TexHopManifestNode '//f:Application/u:VisualElements'
if ($visual.Square150x150Logo -cne 'Assets\Square150x150Logo.png' -or
    $visual.Square44x44Logo -cne 'Assets\Square44x44Logo.png' -or
    $manifest.Package.Properties.Logo -cne 'Assets\StoreLogo.png' -or
    $visual.Description -cne 'ms-resource:Description' -or
    $manifest.Package.Properties.Description -cne $visual.Description) { throw 'Invalid visual resources.' }
Add-Type -AssemblyName System.Drawing
foreach ($asset in @{Name='StoreLogo';Size=50},@{Name='Square44x44Logo';Size=44},
                   @{Name='Square150x150Logo';Size=150},@{Name='AppIcon';Size=300}) {
    $dir=if ($asset.Name -eq 'AppIcon') {$work} else {Join-Path $Payload 'Assets'}
    $image=[Drawing.Image]::FromFile((Join-Path $dir ($asset.Name+'.png')))
    try {
        if ($image.Width -ne $asset.Size -or $image.Height -ne $asset.Size -or
            $image.RawFormat.Guid -ne [Drawing.Imaging.ImageFormat]::Png.Guid) {
            throw "Unexpected icon size or format for $($asset.Name)"
        }
    } finally { $image.Dispose() }
}

$dump=Join-Path $work 'pri-check.xml'
& $MakePri dump /if (Join-Path $Payload 'resources.pri') /of $dump /dt detailed /o | Out-Null
if ($LASTEXITCODE) { throw 'Could not inspect the Store resource index.' }
[xml]$index=Get-Content -Raw -Encoding utf8 -LiteralPath $dump
$candidates=$index.SelectNodes('/PriInfo/ResourceMap[@name="Leafuke.TexHop"]/ResourceMapSubtree[@name="Resources"]/NamedResource[@name="Description"]/Candidate')
$languages='en-US','zh-CN'
if ($candidates.Count -ne $languages.Count -or
    (Compare-Object $languages $manifest.Package.Resources.Resource.Language -CaseSensitive)) {
    throw 'Expected exactly the two supported languages.'
}
foreach ($language in $languages) {
    $candidate=@($candidates | Where-Object { $_.QualifierSet.Qualifier.value -ceq $language })
    $stringFile=Join-Path $root "packaging/msix/Strings/$language/Resources.resw"
    [xml]$resources=Get-Content -Raw -Encoding utf8 -LiteralPath $stringFile
    $text=$resources.SelectSingleNode('/root/data[@name="Description"]/value').InnerText
    if (!$text -or $candidate.Count -ne 1 -or $candidate[0].Value -cne $text) {
        throw "Mismatched Description for $language"
    }
}
Write-Output "Verified unsigned TexHop $wanted x64, disabled sign-in task, en-US + zh-CN, four PNGs and all payload bytes."
