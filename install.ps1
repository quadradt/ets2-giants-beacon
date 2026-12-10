# Installiert ets2-giants-beacon unter Windows: kopiert das Plugin in den Spielordner
# und legt die Konfiguration an. Aufruf: Rechtsklick -> "Mit PowerShell ausführen"
# oder install.bat doppelklicken. Für ATS: install.bat ats
param([switch]$ats, [string]$game = "")
$ErrorActionPreference = "Stop"
$name = if ($ats -or $args -contains "ats") { "American Truck Simulator" } else { "Euro Truck Simulator 2" }
$dll = Join-Path $PSScriptRoot "ets2_giants_beacon.dll"
if (-not (Test-Path $dll)) { throw "ets2_giants_beacon.dll fehlt neben install.ps1." }

if (-not $game) {
    $steam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { throw "Steam nicht gefunden – Spielordner mit -game angeben." }
    $libs = @($steam)
    $vdf = Join-Path $steam "steamapps\libraryfolders.vdf"
    if (Test-Path $vdf) {
        $libs += Select-String -Path $vdf -Pattern '"path"\s+"([^"]+)"' -AllMatches |
            ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value -replace '\\\\', '\' }
    }
    foreach ($l in $libs) {
        $p = Join-Path $l "steamapps\common\$name"
        if (Test-Path $p) { $game = $p; break }
    }
}
if (-not $game -or -not (Test-Path $game)) { throw "Spielordner von '$name' nicht gefunden – mit -game angeben." }

$plugins = Join-Path $game "bin\win_x64\plugins"
New-Item -ItemType Directory -Force -Path $plugins | Out-Null
Copy-Item $dll $plugins -Force
Write-Host "Plugin installiert: $plugins\ets2_giants_beacon.dll"

$cfg = Join-Path $env:APPDATA "ets2-beacon"
New-Item -ItemType Directory -Force -Path $cfg | Out-Null
$cfgFile = Join-Path $cfg "config"
if (-not (Test-Path $cfgFile)) {
    "# auto = am LKW erkennen, round = immer drehen, blink = immer blinken`nmode=auto`n# wenn auto nichts erkennt`nfallback=round`n" |
        Set-Content -Path $cfgFile -Encoding ascii -NoNewline
}
Write-Host "Konfiguration: $cfgFile"
Write-Host 'Fertig. Beim Spielstart den Hinweis "Advanced SDK features" mit OK bestaetigen.'
