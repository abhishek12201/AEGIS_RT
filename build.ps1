param(
    [string]$SdpEnvironment = "C:\Users\asalu\qnx800\qnxsdp-env.bat",
    [string]$OutputDirectory = (Join-Path $PSScriptRoot "build")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $SdpEnvironment)) {
    throw "QNX SDP environment not found: $SdpEnvironment"
}

New-Item -ItemType Directory -Force $OutputDirectory | Out-Null

foreach ($oldOutput in @(
    (Join-Path $OutputDirectory "controller"),
    (Join-Path $OutputDirectory "supervisor"),
    (Join-Path $OutputDirectory "bridge")
)) {
    if (Test-Path $oldOutput) {
        Remove-Item -Force $oldOutput
    }
}

$projectDirectory = $PSScriptRoot
$commonFlags = '-Vgcc_ntox86_64 -Wall -Wextra -Werror -I.'
$controllerOutput = Join-Path $OutputDirectory "controller"
$supervisorOutput = Join-Path $OutputDirectory "supervisor"
$bridgeOutput = Join-Path $OutputDirectory "bridge"

$command = 'call "' + $SdpEnvironment + '" >nul && cd /d "' + $projectDirectory + '" && qcc ' + $commonFlags + ' main.c -o "' + $controllerOutput + '" && qcc ' + $commonFlags + ' supervisor.c -o "' + $supervisorOutput + '" && qcc ' + $commonFlags + ' bridge\bridge.c -lsocket -o "' + $bridgeOutput + '"'

cmd /d /c $command
if ($LASTEXITCODE -ne 0) {
    throw "QNX build failed with exit code $LASTEXITCODE"
}

Get-Item $controllerOutput, $supervisorOutput, $bridgeOutput |
    Format-Table Name, Length, LastWriteTime
