# SPDX-License-Identifier: AGPL-3.0-or-later
# Windows setup: AVR toolchain, Git Bash, isolated Python environment and IWAD.
$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

Write-Host "ArduiDOOM setup (Windows)"
Write-Host "[1/5] AVR toolchain"
if (-not (Get-Command avr-gcc -ErrorAction SilentlyContinue)) {
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        winget install --id ZakKemble.avr-gcc --source winget --accept-package-agreements --accept-source-agreements
    } else { throw "Install avr-gcc/avrdude manually; winget is unavailable." }
}
if (-not (Get-Command avrdude -ErrorAction SilentlyContinue)) {
    Write-Host "avrdude must be available on PATH after installing the AVR toolchain."
}

Write-Host "[2/5] Git for Windows (needed by avr/build.sh)"
$GitBash = @("C:\Program Files\Git\bin\bash.exe", "C:\Program Files (x86)\Git\bin\bash.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $GitBash) {
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        winget install --id Git.Git --source winget --accept-package-agreements --accept-source-agreements
    } else { throw "Install Git for Windows from https://git-scm.com/download/win." }
}

Write-Host "[3/5] Python and virtual environment"
$Python = Get-Command python -ErrorAction SilentlyContinue
if (-not $Python) {
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        winget install --id Python.Python.3.12 --source winget --accept-package-agreements --accept-source-agreements
    } else { throw "Install Python 3.12+ and reopen PowerShell." }
}
$Python = Get-Command python -ErrorAction SilentlyContinue
if (-not $Python) { throw "Python was installed. Open a new terminal and rerun setup." }
if (-not (Test-Path ".venv\Scripts\python.exe")) {
    & $Python.Source -m venv .venv
}
& ".venv\Scripts\python.exe" -m pip install --upgrade pip
& ".venv\Scripts\python.exe" -m pip install -r requirements.txt

Write-Host "[4/5] Checking AVR compiler"
if (-not (Get-Command avr-gcc -ErrorAction SilentlyContinue)) {
    throw "avr-gcc is not on PATH. Open a new terminal and rerun setup."
}

Write-Host "[5/5] DOOM shareware IWAD"
$WadPath = Join-Path $RepoRoot "wad\doom1.wad"
New-Item -ItemType Directory -Force -Path (Join-Path $RepoRoot "wad") | Out-Null
if (-not (Test-Path $WadPath)) {
    Invoke-WebRequest -Uri "https://distro.ibiblio.org/pub/linux/distributions/slitaz/sources/packages/d/doom1.wad" -OutFile $WadPath
} else { Write-Host "wad\doom1.wad already exists; keeping it." }

Write-Host ""
Write-Host "Setup complete! Launch with: .\launch.bat"
