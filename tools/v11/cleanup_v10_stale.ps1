# Remove stale V10 test files that zip extraction cannot delete on its own.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path))
$stale = @(
    'src\ui\web\src\components\LiquidGlassFilter.test.tsx',
    'src\ui\web\src\hooks\useLiquidWave.test.ts',
    'src\ui\web\src\hooks\useLiquidWave.coupling.test.tsx',
    'src\ui\web\src\hooks\useLiquidWave.retreat.test.tsx',
    'src\ui\web\src\lib\liquidWaveVisualContract.test.ts'
)
foreach ($rel in $stale) {
    $full = Join-Path $root $rel
    if (Test-Path -LiteralPath $full) {
        Remove-Item -LiteralPath $full -Force
        Write-Host "[removed] $rel"
    }
}
Write-Host "[OK] V10 stale test cleanup complete"
