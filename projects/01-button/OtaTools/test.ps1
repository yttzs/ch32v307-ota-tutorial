param([string]$HostCompiler = 'gcc')
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    python .\OtaTools\verify.py
    if ($LASTEXITCODE -ne 0) { throw 'Artifact verification failed' }
    & $HostCompiler -O2 -std=c99 -Wall -Wextra -Werror -IUser User/ota.c OtaTools/test_recovery.c -o OtaTools/test_recovery.exe
    if ($LASTEXITCODE -ne 0) { throw 'Host compilation failed' }
    & .\OtaTools\test_recovery.exe
    if ($LASTEXITCODE -ne 0) { throw 'Recovery verification failed' }
} finally { Pop-Location }
