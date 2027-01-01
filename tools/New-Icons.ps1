# Rebuild our original pi mark at the sizes used by Explorer, the tray and dialogs.
param([string]$MsixAssets)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$destination = Join-Path $PSScriptRoot '..\resources'
$palettes = @{
    'texhop' = @('#099D90','#066168')
    'automatic' = @('#7661F1','#4832B7')
    'warning' = @('#ED6467','#A62236')
    'armed' = @('#4495FF','#254ACC')
    'working' = @('#EC9517','#B4500B')
    'paused' = @('#8795A6','#525D69')
}
foreach($entry in $palettes.GetEnumerator()) {
    $sizes = if($entry.Key -eq 'texhop') {16,20,24,32,40,48,64,128,256} else {16,20,24,32,40,48}
    if ($MsixAssets) {
        if ($entry.Key -ne 'texhop') {continue}
        $names=@{44='Square44x44Logo';50='StoreLogo';150='Square150x150Logo';300='AppIcon'}
        $sizes=@($names.Keys)
    }
    $stream = [System.IO.MemoryStream]::new()
    $writer = [System.IO.BinaryWriter]::new($stream)
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$sizes.Length)
    $offset = 6 + 16 * $sizes.Length
    $images = [System.Collections.Generic.List[byte[]]]::new()
    foreach($size in $sizes){
        $bitmap = [System.Drawing.Bitmap]::new($size, $size)
        $g = [System.Drawing.Graphics]::FromImage($bitmap)
        $g.SmoothingMode = 'AntiAlias'
        $g.ScaleTransform($size/64.0,$size/64.0)
        $g.TranslateTransform(-0.5,-0.5)
        $box = [System.Drawing.Drawing2D.GraphicsPath]::new()
        $box.AddArc(2,2,28,28,180,90)
        $box.AddArc(34,2,28,28,270,90)
        $box.AddArc(34,34,28,28,0,90)
        $box.AddArc(2,34,28,28,90,90)
        $box.CloseFigure()
        $brush = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
            [System.Drawing.Rectangle]::new(0,0,64,64),
            [System.Drawing.ColorTranslator]::FromHtml($entry.Value[0]),
            [System.Drawing.ColorTranslator]::FromHtml($entry.Value[1]),65.0)
        $g.FillPath($brush,$box)
        $edge=[System.Drawing.Pen]::new([System.Drawing.Color]::FromArgb(100,255,255,255),1.5)
        $g.DrawPath($edge,$box)
        $pen = [System.Drawing.Pen]::new([System.Drawing.Color]::White,6.8)
        $pen.StartCap='Round'
        $pen.EndCap='Round'
        $pen.LineJoin='Round'
        $g.DrawBezier($pen,14,25,16,20,19,20,24,20)
        $g.DrawLine($pen,24,20,49,20)
        $g.DrawBezier($pen,25,21,24,31,24,40,18,46)
        $g.DrawBezier($pen,40,21,36,40,36,52,49,44)
        $g.Dispose()
        if ($MsixAssets) {
            $bitmap.Save((Join-Path $MsixAssets ($names[$size]+'.png')), [System.Drawing.Imaging.ImageFormat]::Png)
            foreach($obj in @($box,$pen,$edge,$brush,$bitmap)){$obj.Dispose()}
            continue
        }
        $buf=[System.IO.MemoryStream]::new()
        $bitmap.Save($buf,[System.Drawing.Imaging.ImageFormat]::Png)
        $images.Add($buf.ToArray())
        $writer.Write([byte]($size % 256))
        $writer.Write([byte]($size % 256))
        $writer.Write([uint16]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([uint32]$buf.Length)
        $writer.Write([uint32]$offset)
        $offset+=$buf.Length
        foreach($obj in @($box,$pen,$edge,$brush,$buf,$bitmap)){$obj.Dispose()}
    }
    if ($MsixAssets) { $writer.Dispose(); $stream.Dispose(); continue }
    foreach($data in $images){$writer.Write($data)}
    $writer.Flush()
    [System.IO.File]::WriteAllBytes((Join-Path $destination ($entry.Key+'.ico')), $stream.ToArray())
    $writer.Dispose()
    $stream.Dispose()
}
