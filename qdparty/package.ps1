# Makes the zip players download: UE4SS 4.0.0 and QDParty, laid out so that it is unzipped into the game's folder.
#   .\package.ps1 -Ue4ss <path to the official UE4SS_v4.0.0.zip> -Version 0.10.0 -Out <folder>
# Build a release first (build.bat, without QDP_DEV).
param([Parameter(Mandatory)][string]$Ue4ss, [Parameter(Mandatory)][string]$Version, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$official = "251ad0d1381a241750e036f5918cbf2b5d7ec58ebc608cb2dd09d459d0c81e45" # as published with UE4SS's own release
if ((Get-FileHash $Ue4ss -Algorithm SHA256).Hash -ne $official) { throw "That is not the official UE4SS_v4.0.0.zip." }

$bin = "QueensDomain/Binaries/Win64"
$target = Join-Path $Out "QDParty-$Version.zip"
if (Test-Path $target) { Remove-Item $target }
$from = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $Ue4ss))
$to = [IO.Compression.ZipFile]::Open($target, "Create")
function Add-Bytes([string]$name, [byte[]]$bytes) { $s = $to.CreateEntry($name, "Optimal").Open(); $s.Write($bytes, 0, $bytes.Length); $s.Dispose() }
function Read-Entry([string]$name) { $m = New-Object IO.MemoryStream; $s = $from.GetEntry($name).Open(); $s.CopyTo($m); $s.Dispose(); , $m.ToArray() }
try {
  foreach ($f in "dwmapi.dll", "ue4ss/UE4SS.dll", "ue4ss/LICENSE") { Add-Bytes "$bin/$f" (Read-Entry $f) }
  # UE4SS's own settings, with the engine version given and every window and reload key off.
  $ini = [Text.Encoding]::UTF8.GetString((Read-Entry "ue4ss/UE4SS-settings.ini"))
  foreach ($x in @(@("MajorVersion", "4"), @("MinorVersion", "27"), @("GraphicsAPI", "dx11"), @("EnableHotReloadSystem", "0"), @("ConsoleEnabled", "0"), @("GuiConsoleEnabled", "0"), @("GuiConsoleVisible", "0"))) {
    if (-not [regex]::IsMatch($ini, "(?m)^$($x[0]) *=")) { throw "UE4SS's settings have no $($x[0])" }
    $ini = [regex]::Replace($ini, "(?m)^$($x[0]) *=[^\r\n]*", "$($x[0]) = $($x[1])")
  }
  Add-Bytes "$bin/ue4ss/UE4SS-settings.ini" ([Text.Encoding]::UTF8.GetBytes($ini))
  Add-Bytes "$bin/ue4ss/Mods/mods.txt" ([Text.Encoding]::ASCII.GetBytes("; QDParty is switched on by its own enabled.txt. UE4SS's extra mods are left out.`r`n"))
  Add-Bytes "$bin/ue4ss/Mods/QDParty/enabled.txt" ([byte[]]@())
  Add-Bytes "$bin/ue4ss/Mods/QDParty/qdparty.example.ini" ([IO.File]::ReadAllBytes("$PSScriptRoot\qdparty.example.ini"))
  Add-Bytes "$bin/ue4ss/Mods/QDParty/dlls/main.dll" ([IO.File]::ReadAllBytes("$PSScriptRoot\build\main.dll"))
  Add-Bytes "QDParty - read me first.txt" ([Text.Encoding]::ASCII.GetBytes(([IO.File]::ReadAllText("$PSScriptRoot\INSTALL.txt") -replace "`r?`n", "`r`n")))
} finally { $to.Dispose(); $from.Dispose() }
"$target $((Get-FileHash $target -Algorithm SHA256).Hash.ToLower())"
