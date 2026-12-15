param(
    [string]$TargetHost = "192.168.56.101",
    [string]$BuildDirectory = (Join-Path $PSScriptRoot "build")
)

$ErrorActionPreference = "Stop"

$controller = Join-Path $BuildDirectory "controller"
$supervisor = Join-Path $BuildDirectory "supervisor"
$bridge = Join-Path $BuildDirectory "bridge"
$uiDirectory = Join-Path $PSScriptRoot "ui"

foreach ($artifact in @($controller, $supervisor, $bridge)) {
    if (-not (Test-Path $artifact)) {
        throw "Missing build output: $artifact. Run .\build.ps1 first."
    }
}
if (-not (Test-Path $uiDirectory)) {
    throw "Missing browser assets: $uiDirectory"
}

Write-Host "SCP will request authentication interactively. Passwords are never stored or embedded."
scp -o MACs=hmac-sha2-512 $supervisor root@${TargetHost}:/tmp/supervisor
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

scp -o MACs=hmac-sha2-512 $controller root@${TargetHost}:/tmp/controller
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

scp -o MACs=hmac-sha2-512 $bridge root@${TargetHost}:/tmp/aegis_bridge
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

ssh -m hmac-sha2-512 root@${TargetHost} "mkdir -p /tmp/aegis-ui"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

foreach ($asset in @("index.html", "styles.css", "app.js")) {
    scp -o MACs=hmac-sha2-512 (Join-Path $uiDirectory $asset) root@${TargetHost}:/tmp/aegis-ui/$asset
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Deploy complete. Connect with:"
Write-Host "ssh -m hmac-sha2-512 root@$TargetHost"
