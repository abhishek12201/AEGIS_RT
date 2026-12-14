# AEGIS RT

> **UNVERIFIED SCAFFOLD** — This repository has not been built with QNX SDP 8.0
or run in QEMU. Nothing here demonstrates QNX execution or safety behavior.

AEGIS RT is intended to demonstrate an independent safety supervisor for a
simulated autonomous robot. The supervisor will monitor a separate controller
and place the simulated robot in `SAFE_STOP` when a qualifying fault occurs.
This is a development scaffold, not a certified or deployable safety system.

## Current status

The available workspace is a Linux x86_64 environment. At scaffold time, no
QNX SDP 8.0 compiler, QNX environment, or QEMU system binary was available.
Consequently:

- The source has not been compiled or run.
- No QNX APIs or IPC behavior have been implemented.
- No build command, target variant, or QEMU launch command has been verified.
- No performance or safety measurements are available.

Do not treat a host build or run as evidence of QNX functionality.

## Project structure

```text
src/
  main.c    Minimal entry-point placeholder; no supervision behavior
```

## Build and run — UNVERIFIED / DEFERRED

There are no build or run commands yet. The exact compiler target, flags, and
QEMU procedure must be determined from the installed QNX SDP 8.0 environment
and its documentation/examples. They must be recorded here only after they
have been verified on that target.

## First milestone: prove QNX execution

Do not proceed to controller/supervisor processes or IPC until all of these
steps have been completed with the actual QNX environment:

1. Make the QNX SDP 8.0 toolchain and supported QEMU target accessible.
2. Identify the installed compiler target and build workflow from that SDK.
3. Build the minimal entry point using the verified QNX toolchain.
4. Run it in QEMU and record the actual SDK, target, and result here.

After Milestone 1 is verified, implement the independent processes and
QNX-native message passing using APIs confirmed in the installed SDK.
