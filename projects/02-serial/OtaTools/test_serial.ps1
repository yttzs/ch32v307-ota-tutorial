param([string]$HostCompiler = 'gcc')
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    python .\OtaTools\verify.py
    if ($LASTEXITCODE -ne 0) { throw 'Artifact validation failed' }
    & $HostCompiler -O2 -std=c99 -Wall -Wextra -Werror -IOtaTools/source -shared OtaTools/source/ota.c OtaTools/source/serial_protocol.c OtaTools/host_bridge.c -o OtaTools/host_bridge.dll
    if ($LASTEXITCODE -ne 0) { throw 'Host compilation failed' }
    python .\OtaTools\test_serial.py
    if ($LASTEXITCODE -ne 0) { throw 'Serial integration tests failed' }
} finally { Pop-Location }
