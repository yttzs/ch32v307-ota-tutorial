param([string]$HostCompiler = 'gcc')
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    & $HostCompiler -O2 -std=c99 -Wall -Wextra -Wno-misleading-indentation -Werror -IOtaTools/source -shared OtaTools/source/ota.c OtaTools/source/serial_protocol.c OtaTools/source/wifi_http.c OtaTools/source/esp_wifi.c OtaTools/host_bridge.c OtaTools/wifi_test_bridge.c -o OtaTools/wifi_tests.dll
    if ($LASTEXITCODE -ne 0) { throw 'Host build failed' }
    python .\OtaTools\test_wifi.py
    if ($LASTEXITCODE -ne 0) { throw 'WiFi integration tests failed' }
} finally { Pop-Location }
