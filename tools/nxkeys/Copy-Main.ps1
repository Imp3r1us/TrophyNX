<#
.SYNOPSIS
  Copies only the `main` file (the game's code, ~60 MB) of your unpacked games to the Switch, for the games whose save is
  encrypted with a key kept in that code (definitions with "decrypt").

.DESCRIPTION
  TrophyNX finds the save key in the game's `exefs/main`. The system doesn't let the app open it from the installed game
  (error 2002-6001), so a copy on the SD card does it: `sdmc:/switch/TrophyNX/keys/<TITLEID>.main`. TrophyNX tries it, writes
  the small key file (for example sifu.txt) and says the copy can be deleted.

  Needs: the Switch connected in MTP mode (DBI), and your own game dumped and unpacked (NSP-Unpacker folders with
  extraction.json, or nxdumptool ExeFS dumps in a folder named after the title id). Nothing is sent anywhere.

.EXAMPLE
  .\Copy-Main.ps1 -Dumps C:\Users\me\Downloads\NSP-Unpacker -DryRun
  .\Copy-Main.ps1 -Dumps C:\Users\me\Downloads\NSP-Unpacker
#>
param(
  [Parameter(Mandatory = $true)][string]$Dumps,                  # folder holding the unpacked games (one sub-folder each)
  [string[]]$Definitions = @(),                                   # extra folders of game definitions (.json) to read "decrypt" from
  [switch]$DryRun,                                                # only say what would be copied
  [switch]$Force                                                  # copy even if the key file or a copy is already on the SD card
)
$ErrorActionPreference = 'Stop'

# 1. games that need it: definitions with a "decrypt" (the built-in ones, plus any folder given)
$defDirs = @((Join-Path $PSScriptRoot '..\..\romfs\games')) + $Definitions
$need = @{}
foreach ($d in $defDirs) {
  if (-not (Test-Path $d)) { continue }
  foreach ($f in Get-ChildItem $d -Filter *.json) {
    try { $j = Get-Content $f.FullName -Raw | ConvertFrom-Json } catch { continue }
    if ($j.decrypt -eq 'aes-ecb' -and $j.title_id) { $need[$j.title_id.ToUpper()] = @{ name = $j.name; keyFile = $j.key_file } }
  }
}
if (-not $need.Count) { Write-Host 'No definition with "decrypt": "aes-ecb" found (give the folder with -Definitions).'; return }

# 2. your dumps: the title id from extraction.json, else from the folder name
$found = @()
foreach ($dir in Get-ChildItem $Dumps -Directory) {
  $main = Join-Path $dir.FullName 'exefs\main'
  if (-not (Test-Path $main)) { $main = Join-Path $dir.FullName 'main' }
  if (-not (Test-Path $main)) { continue }
  $id = $null
  $ex = Join-Path $dir.FullName 'extraction.json'
  if (Test-Path $ex) {
    try { $e = Get-Content $ex -Raw | ConvertFrom-Json; $g = @($e) | Where-Object { $_.kind -eq 'game' } | Select-Object -First 1; if ($g) { $id = $g.title_id.ToUpper() } } catch { }
  }
  if (-not $id -and $dir.Name -match '^[0-9A-Fa-f]{16}$') { $id = $dir.Name.ToUpper() }
  if ($id -and $need.ContainsKey($id)) { $found += [pscustomobject]@{ Id = $id; Name = $need[$id].name; KeyFile = $need[$id].keyFile; Main = $main } }
}
if (-not $found) { Write-Host "No unpacked game of the encrypted-save list found in $Dumps."; return }

# 3. the Switch (MTP)
$sh = New-Object -ComObject Shell.Application
$sw = $sh.NameSpace(17).Items() | Where-Object { $_.Name -eq 'Switch' } | Select-Object -First 1
function Get-SwitchFolder([string[]]$parts) {
  $f = $sw.GetFolder
  foreach ($p in $parts) { $n = $f.Items() | Where-Object { $_.Name -eq $p } | Select-Object -First 1; if (-not $n) { return $null }; $f = $n.GetFolder }
  return $f
}
$keys = $null
if (-not $DryRun) {
  if (-not $sw) { throw 'Switch not found: connect it in MTP mode (DBI) first.' }
  $keys = Get-SwitchFolder @('1: SD Card', 'switch', 'TrophyNX', 'keys')
  if (-not $keys) { throw 'switch/TrophyNX/keys not found on the SD card (open TrophyNX once so it exists).' }
}
$have = @(); if ($keys) { $have = @($keys.Items() | ForEach-Object { $_.Name }) }

foreach ($g in $found) {
  $size = [math]::Round((Get-Item $g.Main).Length / 1MB, 1)
  $copyName = "$($g.Id).main"
  if (-not $Force -and ($have -contains $g.KeyFile)) { Write-Host "$($g.Name): $($g.KeyFile) is already on the SD card, nothing to do."; continue }
  if (-not $Force -and ($have -contains $copyName)) { Write-Host "$($g.Name): $copyName is already on the SD card."; continue }
  if ($DryRun) { Write-Host "[dry run] $($g.Name): would copy $($g.Main) ($size MB) as keys/$copyName"; continue }
  $tmp = Join-Path ([IO.Path]::GetTempPath()) $copyName
  Copy-Item $g.Main $tmp -Force
  Write-Host "$($g.Name): copying $size MB to keys/$copyName (MTP is slow, a few minutes)..."
  $keys.CopyHere($tmp, 4 + 16 + 1024)
  # CopyHere returns at once: wait for the file to show up on the device
  for ($i = 0; $i -lt 360; $i++) {
    Start-Sleep -Seconds 2
    $keys = Get-SwitchFolder @('1: SD Card', 'switch', 'TrophyNX', 'keys')
    if ($keys.Items() | Where-Object { $_.Name -eq $copyName }) { Start-Sleep -Seconds 3; break }
  }
  Remove-Item $tmp -Force -ErrorAction SilentlyContinue
  Write-Host "$($g.Name): done. Open TrophyNX: it finds the key, writes $($g.KeyFile) and says the copy can be deleted."
}
Write-Host 'Check the size of the copied file on the SD card (MTP sometimes skips the first replace); never share these files.'
