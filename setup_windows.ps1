# Fase 1 no Windows: instala dependencias via winget (se faltarem) e roda tools\build.py
# Uso:  .\setup_windows.ps1 [Driver.ipa | Driver...zip.001 Driver...zip.002] [-Out pasta]
param(
  [Parameter(ValueFromRemainingArguments = $true)][string[]]$Inputs,
  [string]$Out
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $Out) { $Out = Join-Path $root 'saida' }

function Say($m)  { Write-Host "[setup] $m" -ForegroundColor Cyan }
function Fail($m) { Write-Host "[setup] ERRO: $m" -ForegroundColor Red; exit 1 }
function Refresh-Path {
  $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
}
function Have-Winget { return [bool](Get-Command winget -ErrorAction SilentlyContinue) }
function Winget-Install($id) {
  if (-not (Have-Winget)) { Fail "winget nao encontrado. Instale 'App Installer' na Microsoft Store (ou instale Python, LLVM e WinLibs/MinGW manualmente) e rode de novo." }
  Say "instalando $id (pode pedir confirmacao do Windows)"
  winget install -e --id $id --accept-package-agreements --accept-source-agreements --silent
  Refresh-Path
}

# ---------- Python (ignora o atalho falso da Microsoft Store) ----------
function Find-Python {
  $c = @()
  if (Get-Command py -ErrorAction SilentlyContinue) { $c += ,@('py', '-3') }
  if (Get-Command python -ErrorAction SilentlyContinue) { $c += ,@('python') }
  foreach ($d in (Get-ChildItem "$env:LOCALAPPDATA\Programs\Python" -Directory -ErrorAction SilentlyContinue)) {
    $p = Join-Path $d.FullName 'python.exe'; if (Test-Path $p) { $c += ,@($p) }
  }
  foreach ($cmd in $c) {
    try {
      $exe = $cmd[0]; $rest = @(); if ($cmd.Count -gt 1) { $rest = $cmd[1..($cmd.Count - 1)] }
      $v = & $exe @rest -c "import sys;print(sys.version_info[0])" 2>$null
      if ($LASTEXITCODE -eq 0 -and "$v".Trim() -eq '3') { return ,$cmd }
    } catch { }
  }
  return $null
}
$py = Find-Python
if (-not $py) { Winget-Install 'Python.Python.3.12'; $py = Find-Python }
if (-not $py) { Fail 'Python 3 nao encontrado apos a instalacao. Feche e abra este script de novo.' }
Say ("python: " + ($py -join ' '))

# ---------- llvm-objdump ----------
function Find-Tool($names, $extraDirs, $searchGlobs) {
  foreach ($n in $names) { $g = Get-Command $n -ErrorAction SilentlyContinue; if ($g) { return $g.Source } }
  foreach ($d in $extraDirs) { foreach ($n in $names) { $p = Join-Path $d $n; if (Test-Path $p) { return $p } } }
  foreach ($gl in $searchGlobs) {
    foreach ($n in $names) {
      $f = Get-ChildItem -Path $gl -Filter $n -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
      if ($f) { return $f.FullName }
    }
  }
  return $null
}
$pk = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages"
$objdump = Find-Tool @('llvm-objdump.exe') @('C:\Program Files\LLVM\bin') @($pk)
if (-not $objdump) { Winget-Install 'LLVM.LLVM'; $objdump = Find-Tool @('llvm-objdump.exe') @('C:\Program Files\LLVM\bin') @($pk) }
if (-not $objdump) { Fail 'llvm-objdump.exe nao encontrado apos instalar o LLVM.' }
Say "llvm-objdump: $objdump"

# ---------- compilador C (MinGW gcc via WinLibs; traz os headers, nao precisa do Visual Studio) ----------
$gcc = Find-Tool @('gcc.exe') @() @("$pk\BrechtSanders.WinLibs*")
if (-not $gcc) { $gcc = Find-Tool @('gcc.exe') @() @() }
if (-not $gcc) { Winget-Install 'BrechtSanders.WinLibs.POSIX.UCRT'; $gcc = Find-Tool @('gcc.exe') @() @("$pk\BrechtSanders.WinLibs*") }
if (-not $gcc) { Fail 'gcc.exe nao encontrado apos instalar o WinLibs.' }
$env:Path = (Split-Path -Parent $gcc) + ';' + $env:Path   # gcc precisa achar cc1 e as DLLs
Say "gcc: $gcc"

# ---------- ffmpeg (decodifica musica .m4a e filmes .m4v) ----------
$ff = Find-Tool @('ffmpeg.exe') @() @("$pk\Gyan.FFmpeg*")
if (-not $ff) { Winget-Install 'Gyan.FFmpeg'; $ff = Find-Tool @('ffmpeg.exe') @() @("$pk\Gyan.FFmpeg*") }
if ($ff) { $env:DRIVER_FFMPEG_PATH = $ff; Say "ffmpeg: $ff" } else { Write-Host "[setup] AVISO: ffmpeg nao instalado: o jogo vai rodar sem musica e sem filmes." -ForegroundColor Yellow }

# ---------- entrada: argumentos ou procura automatica ----------
function Find-Inputs {
  $dirs = @((Get-Location).Path, $root, (Split-Path -Parent $root), "$env:USERPROFILE\Downloads", "$env:USERPROFILE\Desktop") | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique
  foreach ($d in $dirs) {
    $ipa = Get-ChildItem $d -Filter '*.ipa' -File -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($ipa) { return @($ipa.FullName) }
    $p1 = Get-ChildItem $d -Filter '*.001' -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '(?i)driver' } | Select-Object -First 1
    if ($p1) {
      $prefix = $p1.Name.Substring(0, $p1.Name.Length - 4)
      return @(Get-ChildItem $d -File | Where-Object { $_.Name -match ('^' + [regex]::Escape($prefix) + '\.\d{3}$') } | Sort-Object Name | ForEach-Object { $_.FullName })
    }
  }
  return @()
}
if (-not $Inputs -or $Inputs.Count -eq 0) { $Inputs = Find-Inputs }
if (-not $Inputs -or $Inputs.Count -eq 0) { Fail 'Nenhum .ipa / .001 encontrado. Passe o caminho: .\setup_windows.ps1 "C:\caminho\Driver.ipa"' }
Say ("entrada: " + ($Inputs -join ', '))

# ---------- roda a fase 1 ----------
$exe = $py[0]; $pre = @(); if ($py.Count -gt 1) { $pre = $py[1..($py.Count - 1)] }
& $exe @pre -I (Join-Path $root 'tools\build.py') @Inputs -o $Out --cc $gcc --objdump $objdump
if ($LASTEXITCODE -ne 0) { Fail "a fase 1 falhou (codigo $LASTEXITCODE). Veja as mensagens acima." }
Say "concluido. C gerado em: $Out\lift"

# ---------- APK (opcional) ----------
$ans = Read-Host "Gerar o APK Android agora? Precisa de Android Studio (SDK+NDK) instalado. [s/N]"
if ($ans -match '^[sSyY]') {
  & $exe @pre -I (Join-Path $root 'tools\android.py') build -w $Out --abi arm64-v8a
  if ($LASTEXITCODE -ne 0) { Write-Host "[setup] APK nao gerado (veja as mensagens acima)." -ForegroundColor Yellow }
}
