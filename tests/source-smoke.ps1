$ErrorActionPreference = "Stop"

$requiredSourcePatterns = @{
    "main.c" = @(
        "--crash",
        "--freeze",
        "--stale",
        "--deadline",
        "SIGUSR1",
        "MsgSend"
    )
    "supervisor.c" = @(
        "TimerTimeout",
        "HEARTBEAT TIMEOUT",
        "ROBOT STATE: SAFE_STOP",
        "Rejected stale heartbeat request",
        "Explicit re-arm accepted"
    )
    "aegis_protocol.h" = @(
        "AEGIS_HEARTBEAT_PERIOD_NS",
        "AEGIS_HEARTBEAT_TIMEOUT_NS",
        "AEGIS_REARM_STABILITY_NS"
    )
    "bridge\bridge.c" = @(
        "INADDR_LOOPBACK",
        "8088",
        "AEGIS_MSG_TELEMETRY",
        "SIGUSR1"
    )
    "ui\app.js" = @(
        "/api/telemetry",
        "/api/action",
        "SAFE_STOP"
    )
}

foreach ($file in $requiredSourcePatterns.Keys) {
    $path = Join-Path $PSScriptRoot "..\$file"
    if (-not (Test-Path $path)) {
        throw "Missing required source file: $file"
    }
    $content = Get-Content -Raw $path
    foreach ($pattern in $requiredSourcePatterns[$file]) {
        if (-not $content.Contains($pattern)) {
            throw "$file is missing required implementation marker: $pattern"
        }
    }
}

Write-Host "Source smoke check passed."
