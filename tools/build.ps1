param(
    [string]$ChromiumSrc = "E:\SoftWare\chromium-156.0.8078.47.1\src",
    [string]$Repo = "E:\SoftWare\LinChuanV8\lengjing-engine",
    [string]$OutDir = "out/Mirage",
    [string]$Gn = "D:\depot_tools\gn.bat",
    [string]$Ninja = "D:\depot_tools\autoninja.bat"
)

$ErrorActionPreference = "Stop"

$link = Join-Path $ChromiumSrc "lengjing_engine"
if (-not (Test-Path -LiteralPath $link)) {
    Write-Host "Creating junction: $link -> $Repo"
    cmd /c mklink /J "$link" "$Repo" | Out-Null
}

Push-Location $ChromiumSrc
try {
    & $Gn gen $OutDir
    if ($LASTEXITCODE -ne 0) { throw "gn gen failed" }
    & $Ninja -C $OutDir lengjing_engine
    if ($LASTEXITCODE -ne 0) { throw "ninja failed" }
    $pyd = Join-Path (Join-Path $ChromiumSrc $OutDir) "LengJingEngine.pyd"
    if (Test-Path -LiteralPath $pyd) {
        $size = [math]::Round((Get-Item -LiteralPath $pyd).Length / 1MB, 1)
        Write-Host "Built: $pyd ($size MB)"
    }
} finally {
    Pop-Location
}
