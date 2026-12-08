# Installe bin\HDRToggle.exe (ou celui posÃ© Ã  cÃ´tÃ© de ce script) dans %LOCALAPPDATA%\Programs\HDRToggle,
# crÃ©e un raccourci Â« HDR Toggle Â» dans le menu DÃ©marrer et lance l'application. Aucun droit administrateur.
$ErrorActionPreference = 'Stop'
$exe = Join-Path $PSScriptRoot 'bin\HDRToggle.exe'
if (-not (Test-Path $exe)) { $exe = Join-Path $PSScriptRoot 'HDRToggle.exe' }
if (-not (Test-Path $exe)) { throw 'HDRToggle.exe introuvable : tÃ©lÃ©chargez-le depuis les Releases ou lancez build.ps1' }
$dst = Join-Path $env:LOCALAPPDATA 'Programs\HDRToggle'
Get-Process HDRToggle -ErrorAction SilentlyContinue | ForEach-Object { $_.Kill(); $_.WaitForExit(5000) | Out-Null }
New-Item -ItemType Directory -Force $dst | Out-Null
Copy-Item $exe $dst -Force
$s = (New-Object -ComObject WScript.Shell).CreateShortcut("$env:APPDATA\Microsoft\Windows\Start Menu\Programs\HDR Toggle.lnk")
$s.TargetPath = Join-Path $dst 'HDRToggle.exe'
$s.WorkingDirectory = $dst
$s.Description = 'Activer / dÃ©sactiver le HDR'
$s.Save()
Start-Process (Join-Path $dst 'HDRToggle.exe')
Write-Host "OK : HDR Toggle installÃ© dans $dst"