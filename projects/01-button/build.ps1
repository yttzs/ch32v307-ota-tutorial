param([string]$Toolchain = '')
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Toolchain) { python .\OtaTools\build.py --toolchain $Toolchain }
    else { python .\OtaTools\build.py }
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    python .\OtaTools\verify.py
    if ($LASTEXITCODE -ne 0) { throw 'Verification failed' }
} finally { Pop-Location }
