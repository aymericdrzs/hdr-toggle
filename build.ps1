# Compile bin\HDRToggle.exe (C natif) avec Zig : winget install zig.zig
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'src'
$out = Join-Path $PSScriptRoot 'bin'
New-Item -ItemType Directory -Force $out | Out-Null

$zig = (Get-Command zig -ErrorAction SilentlyContinue).Source
if (-not $zig) { $zig = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter zig.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
if (-not $zig) { throw 'Zig introuvable : installez-le avec  winget install zig.zig' }
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"

# Regroupe des PNG (une taille chacun) dans un .ico
function New-Ico([string]$path, [string[]]$pngs) {
    $w = New-Object IO.BinaryWriter([IO.File]::Create($path))
    try {
        $data = @($pngs | ForEach-Object { , [IO.File]::ReadAllBytes($_) })
        $w.Write([int16]0); $w.Write([int16]1); $w.Write([int16]$data.Count)
        $offset = 6 + 16 * $data.Count
        foreach ($d in $data) {
            $size = [int]$d[19] + 256 * [int]$d[18]
            $b = [byte]($(if ($size -ge 256) { 0 } else { $size }))
            $w.Write($b); $w.Write($b); $w.Write([byte]0); $w.Write([byte]0)
            $w.Write([int16]1); $w.Write([int16]32); $w.Write([int32]$d.Length); $w.Write([int32]$offset)
            $offset += $d.Length
        }
        foreach ($d in $data) { $w.Write($d) }
    } finally { $w.Close() }
}

# 1) IcÃ´nes, dessinÃ©es par un petit outil de build (GDI+ utilisÃ© ici seulement, pas dans l'exe)
$tmp = Join-Path $env:TEMP 'HDRToggle_build'
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
$ico = Join-Path $src 'ico'
New-Item -ItemType Directory -Force $tmp, $ico | Out-Null
& $csc /nologo /codepage:65001 /r:System.Drawing.dll /target:exe "/out:$tmp\icons.exe" "$src\HdrIcons.cs"
if ($LASTEXITCODE -ne 0) { throw 'Compilation des icÃ´nes Ã©chouÃ©e' }
& "$tmp\icons.exe" $tmp
if ($LASTEXITCODE -ne 0) { throw 'GÃ©nÃ©ration des icÃ´nes Ã©chouÃ©e' }
$sizes = 16, 20, 24, 32, 40, 48, 64
foreach ($k in 'on', 'off', 'na') {
    New-Ico "$ico\hdr_$k.ico" ($sizes | ForEach-Object { "$tmp\$k$_.png" })
}
Copy-Item "$tmp\HDRToggle.ico" "$ico\app_hdr.ico" -Force
Remove-Item $tmp -Recurse -Force

# 2) ExÃ©cutable natif (aucune dÃ©pendance hors Windows)
Push-Location $src
try {
    & $zig cc -target x86_64-windows-gnu -Os -s -municode '-Wl,--subsystem,windows' -Wall `
        'HDRToggle.c' 'HDRToggle.rc' -o "$out\HDRToggle.exe" -lole32 -lshell32 -luser32 -ladvapi32
    if ($LASTEXITCODE -ne 0) { throw 'Compilation Ã©chouÃ©e' }
    Remove-Item "$out\HDRToggle.pdb" -ErrorAction SilentlyContinue
} finally { Pop-Location }
Write-Host "OK -> $out\HDRToggle.exe"