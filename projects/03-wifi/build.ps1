param([string]$Toolchain = '', [switch]$RefreshPackage)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    $buildArgs = @('.\OtaTools\build.py')
    if ($Toolchain) { $buildArgs += @('--toolchain', $Toolchain) }
    if ($RefreshPackage) { $buildArgs += '--refresh-package' }
    python @buildArgs
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    python .\OtaTools\verify.py
    if ($LASTEXITCODE -ne 0) { throw 'Verification failed' }
} finally { Pop-Location }
