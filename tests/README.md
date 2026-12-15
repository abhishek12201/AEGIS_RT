# Host-side smoke test

This repository can only be executed on QNX for an actual IPC and recovery test.
The following Windows-side check is a source-presence test, not a runtime
verification:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\source-smoke.ps1
```

For QNX runtime verification, build and deploy, then follow [README.md](/C:/Projects/AEGIS_RT/README.md).
