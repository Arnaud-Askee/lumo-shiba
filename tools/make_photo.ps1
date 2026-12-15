<#
.SYNOPSIS
  Prepare a photo for Lumo's Photo module (#19): square crop, 466x466, JPEG.

.DESCRIPTION
  Applies the EXIF orientation, crops a square and saves a baseline JPEG
  in data/photos/. Then send it to the board with:  pio run -t uploadfs
  data/photos/ is git-ignored: photos are personal and stay off GitHub.

  The crop is given as fractions of the (rotated) photo:
    -CenterX / -CenterY : centre of the square (0..1, default 0.5)
    -Size               : side of the square as a fraction of the shorter
                          side of the photo (0..1, default 1 = largest square)
  The screen is round: what lies outside the inscribed circle is hidden.

.EXAMPLE
  ./tools/make_photo.ps1 -In C:\photos\shiba.jpg -Out 01.jpg -CenterY 0.4 -Size 0.8
#>
param(
  [Parameter(Mandatory)] [string] $In,
  [Parameter(Mandatory)] [string] $Out,
  [double] $CenterX = 0.5,
  [double] $CenterY = 0.5,
  [double] $Size    = 1.0,
  [int]    $Quality = 85,
  [int]    $Pixels  = 466
)

Add-Type -AssemblyName System.Drawing

$src = [System.Drawing.Image]::FromFile((Resolve-Path $In))
try {
  # EXIF orientation (tag 0x0112): phones often store pixels sideways.
  if ($src.PropertyIdList -contains 0x0112) {
    $o = $src.GetPropertyItem(0x0112).Value[0]
    $flip = switch ($o) {
      3 { 'Rotate180FlipNone' } 6 { 'Rotate90FlipNone' } 8 { 'Rotate270FlipNone' }
      default { $null }
    }
    if ($flip) { $src.RotateFlip([System.Drawing.RotateFlipType]::$flip) }
  }

  $side = [int][Math]::Round([Math]::Min($src.Width, $src.Height) * $Size)
  $x = [int][Math]::Round($src.Width  * $CenterX - $side / 2)
  $y = [int][Math]::Round($src.Height * $CenterY - $side / 2)
  $x = [Math]::Max(0, [Math]::Min($x, $src.Width  - $side))
  $y = [Math]::Max(0, [Math]::Min($y, $src.Height - $side))

  $dst = New-Object System.Drawing.Bitmap $Pixels, $Pixels
  $g = [System.Drawing.Graphics]::FromImage($dst)
  $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $g.PixelOffsetMode   = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
  $g.DrawImage($src,
    (New-Object System.Drawing.Rectangle 0, 0, $Pixels, $Pixels),
    (New-Object System.Drawing.Rectangle $x, $y, $side, $side),
    [System.Drawing.GraphicsUnit]::Pixel)
  $g.Dispose()

  $dir = Join-Path $PSScriptRoot '..\data\photos'
  New-Item -ItemType Directory -Force $dir | Out-Null
  $path = Join-Path $dir $Out

  $codec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() |
           Where-Object { $_.MimeType -eq 'image/jpeg' }
  $ep = New-Object System.Drawing.Imaging.EncoderParameters 1
  $ep.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter(
    [System.Drawing.Imaging.Encoder]::Quality, [long]$Quality)
  $dst.Save($path, $codec, $ep)
  $dst.Dispose()
  Write-Output ("{0}  {1:N0} KB" -f $path, ((Get-Item $path).Length / 1KB))
} finally {
  $src.Dispose()
}
