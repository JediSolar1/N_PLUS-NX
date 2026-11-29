# nplus-nx (2026-11-29): the console package (the brief's step 10), from app\out\<Build>:
#   D:\Codex\N+\Archive\<stamp>_<kind>_<sha12>\
#       COPY_TO_SD\switch\nplus-nx\nplus-nx.nro   the NRO
#       COPY_TO_SD\switch\nplus-nx\renut.toml     the shipped settings (logs on: send back logs\)
#       renut_play.toml, renut_ab.toml, configs\  the other settings (copy one over renut.toml to use it)
#       nplus-nx.elf                              the unstripped ELF of this NRO (a console profile maps to it)
#       nplus-nx.map                              the link map
#       source_<commit>.zip                       the source snapshot (git archive of HEAD; uncommitted changes listed)
#       README.txt                                what to test and how to turn on a console profile
# and refreshes the SD staging folder (D:\Codex\N+\sd_folder\switch\nplus-nx: the NRO and renut.toml) and the SD output
# folder (D:\Codex\N+\sd\switch\nplus-nx: the same plus game_root, a copy of the player's extracted game, which is never
# committed or distributed). Game data goes only into the local SD output.
#   powershell -File tools\package_nplus.ps1 [-Build switch] [-Kind everyday] [-Note "what this build can do"]
param([string]$Build = "switch", [string]$Kind = "everyday", [string]$Note = "", [switch]$NoGameRoot)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$bdir = Join-Path $root "app\out\$Build"
$nro = Join-Path $bdir "renut.nro"
$elf = Join-Path $bdir "renut"
if (-not (Test-Path -LiteralPath $nro)) { throw "no NRO at $nro" }
$sha = (git -C $root rev-parse HEAD).Trim()
$dirty = @(git -C $root status --porcelain)
# Windows PowerShell 5 has no SHA256.HashData (and no Get-FileHash when started from pwsh 7): .NET's ComputeHash.
$hash = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($nro))).Replace('-', '').ToLower()
$stamp = (Get-Item -LiteralPath $nro).LastWriteTime.ToString('yyyyMMdd_HHmm')
$out = Join-Path 'D:\Codex\N+\Archive' "${stamp}_${Kind}_$($hash.Substring(0,12))"
if (Test-Path -LiteralPath $out) { Write-Output "already packaged: $out" } else {
    $sd = Join-Path $out 'COPY_TO_SD\switch\nplus-nx'
    New-Item -ItemType Directory -Force $sd | Out-Null
    Copy-Item -LiteralPath $nro (Join-Path $sd 'nplus-nx.nro')
    $dist = Join-Path $root 'dist\switch\nplus-nx'
    Copy-Item -LiteralPath (Join-Path $dist 'renut.toml') (Join-Path $sd 'renut.toml')
    Copy-Item -LiteralPath (Join-Path $dist 'renut_play.toml'), (Join-Path $dist 'renut_ab.toml') $out
    Copy-Item -LiteralPath (Join-Path $dist 'configs') (Join-Path $out 'configs') -Recurse
    if (Test-Path -LiteralPath $elf) { Copy-Item -LiteralPath $elf (Join-Path $out 'nplus-nx.elf') }
    if (Test-Path -LiteralPath (Join-Path $bdir 'renut.map')) { Copy-Item -LiteralPath (Join-Path $bdir 'renut.map') (Join-Path $out 'nplus-nx.map') }
    git -C $root archive --format=zip -o (Join-Path $out "source_$($sha.Substring(0,12)).zip") HEAD
    $readme = Get-Content -Raw -LiteralPath (Join-Path $root 'docs\nplus-package-readme.txt')
    $readme = $readme.Replace('{BUILT}', (Get-Item -LiteralPath $nro).LastWriteTime.ToString('yyyy-MM-dd HH:mm')).
        Replace('{KIND}', $Kind).Replace('{COMMIT}', $sha).Replace('{SHA256}', $hash).
        Replace('{DIRTY}', $(if ($dirty) { ($dirty -join "`n    ") } else { 'none' })).Replace('{NOTE}', $Note)
    [IO.File]::WriteAllText((Join-Path $out 'README.txt'), $readme, (New-Object Text.UTF8Encoding($false)))
    Write-Output "packaged: $out"
}
foreach ($t in @('D:\Codex\N+\sd_folder\switch\nplus-nx', 'D:\Codex\N+\sd\switch\nplus-nx')) {
    New-Item -ItemType Directory -Force $t | Out-Null
    Copy-Item -LiteralPath $nro (Join-Path $t 'nplus-nx.nro') -Force
    Copy-Item -LiteralPath (Join-Path $root 'dist\switch\nplus-nx\renut.toml') (Join-Path $t 'renut.toml') -Force
}
$gr = 'D:\Codex\N+\sd\switch\nplus-nx\game_root'
if (-not $NoGameRoot -and -not (Test-Path -LiteralPath (Join-Path $gr 'default.xex'))) {
    New-Item -ItemType Directory -Force $gr | Out-Null
    Copy-Item -Path 'D:\Codex\N+\N+_extracted\*' -Destination $gr -Recurse
}
Write-Output "SD staging: D:\Codex\N+\sd_folder\switch\nplus-nx; SD output (with game_root): D:\Codex\N+\sd\switch\nplus-nx"
Write-Output ("NRO {0:N1} MB, sha256 {1}; commit {2}" -f ((Get-Item -LiteralPath $nro).Length / 1MB), $hash, $sha)
