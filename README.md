# AEGIS RT

AEGIS RT is a small QNX SDP 8.0 fault-supervision demonstrator for a
simulated autonomous robot. A separate controller process sends heartbeats
to an independent safety supervisor. When valid heartbeats stop, the
supervisor enters a latched `SAFE_STOP` state.

This project is an engineering demonstrator, not certified safety software
and not a controller for real medical or robotic equipment.

## Problem and proposed solution

An autonomous system should not depend on a failed controller to stop itself.
AEGIS RT separates the controller and supervisor into independent processes
and uses QNX-native message passing for communication.

- Controller: generates heartbeat sequence numbers.
- Supervisor: validates messages and independently measures heartbeat age.
- Safety state: `MONITORING` or latched `SAFE_STOP`.
- Recovery: explicit `SIGUSR1` re-arm after stable heartbeats.

## Verified environment

The implementation is intended for and was manually exercised on:

- QNX SDP 8.0.
- x86_64 target architecture.
- A VirtualBox VM target at `192.168.56.101`.
- GCC 12.2.0 through `qcc -Vgcc_ntox86_64`.

This project was tested in a VirtualBox QNX VM, not in QEMU and not on physical
robot or medical equipment.

## Architecture

```mermaid
flowchart LR
    C[Controller process] -->|QNX name_open / MsgSend| S[AEGIS supervisor]
    S -->|MsgReply state and re-arm result| C
    S -->|Latched safety state| R[SAFE_STOP or MONITORING]
```

The supervisor owns the safety state. Heartbeats can never clear `SAFE_STOP`
automatically. The controller can reconnect after restart, but a new session
also leaves the supervisor latched until explicit re-arming.

## QNX technologies

- `name_attach()` and `name_open()` named message channels.
- `MsgReceive()`, `MsgSend()`, `MsgReply()`, and `MsgError()`.
- `TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, ...)`.
- `CLOCK_MONOTONIC` elapsed-time measurements.
- `SIGUSR1` explicit re-arm request handling.
- Separate controller and supervisor processes.

## Protocol

Each request contains:

- Controller session ID.
- Message type: heartbeat or re-arm.
- Monotonically increasing sequence number.

Constants:

| Item | Value |
|---|---|
| Heartbeat period | 500 ms |
| Heartbeat timeout | 1500 ms |
| Re-arm stability period | 3000 ms |
| Maximum re-arm heartbeat gap | 1000 ms |

The source of these values is [aegis_protocol.h](/C:/Projects/AEGIS_RT/aegis_protocol.h).

Malformed messages, malformed message lengths, zero session IDs, and
non-increasing sequences are rejected. Rejected messages do not refresh the
last-valid-heartbeat timestamp.

## Build

Requirements:

- QNX SDP 8.0 host environment.
- `C:\Users\asalu\qnx800\qnxsdp-env.bat`.
- `qcc -Vgcc_ntox86_64`.

From PowerShell:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

The script:

- Loads the QNX SDP environment.
- Builds [main.c](/C:/Projects/AEGIS_RT/main.c) as `build/controller`.
- Builds [supervisor.c](/C:/Projects/AEGIS_RT/supervisor.c) as `build/supervisor`.
- Uses `-Wall -Wextra -Werror`.
- Stops on a nonzero compiler exit code.

Custom environment or output paths are optional:

```powershell
.\build.ps1 -SdpEnvironment "C:\path\qnxsdp-env.bat" -OutputDirectory "C:\path\build"
```

## Deploy to the VirtualBox QNX VM

The current target address is `192.168.56.101`. Authentication is interactive;
the scripts do not accept or store passwords.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\deploy.ps1
```

Then connect:

```sh
ssh -m hmac-sha2-512 root@192.168.56.101
chmod +x /tmp/supervisor /tmp/controller
```

## Runtime procedure

Run the supervisor first:

```sh
/tmp/supervisor
```

Run the controller in a separate QNX session:

```sh
/tmp/controller
```

### Normal operation

Expected controller output includes:

```text
[AEGIS] Connected to independent supervisor
[AEGIS] Heartbeat #3 acknowledged; supervisor=MONITORING
```

The supervisor prints its monitoring state, heartbeat sequence, threshold,
heartbeat age, counters, and recent event history.

## Fault-injection procedures

### Crash

Start the controller with:

```sh
/tmp/controller --crash
```

It sends and acknowledges one heartbeat, prints `Crash fault active`, and exits.
Wait 1.5 seconds for the supervisor heartbeat timeout.

### Freeze / heartbeat interruption

Start the controller with:

```sh
/tmp/controller --freeze
```

It sends one heartbeat and then remains alive while no longer transmitting.
Wait 1.5 seconds for the supervisor timeout.

The OS-signal method also works:

```sh
pidin ar | grep controller
kill -STOP <controller-pid>
kill -CONT <controller-pid>
```

### Stale / duplicate heartbeat

Start:

```sh
/tmp/controller --stale
```

The controller sends one valid heartbeat and then repeatedly reuses the same
sequence number. The supervisor prints `Rejected stale heartbeat request`.
This rejection does not refresh the last-valid timestamp.

### Deadline violation

Start:

```sh
/tmp/controller --deadline
```

After the first heartbeat, the controller waits two seconds before each later
heartbeat. The 1.5-second deadline expires before the next valid heartbeat,
and the supervisor latches `SAFE_STOP`.

## Recovery

Restart the controller with `/tmp/controller` for the normal re-arm run.

For a controller started after `SAFE_STOP`, remain in the new session for at
least three seconds with heartbeats no more than one second apart. Then send:

```sh
pidin ar | grep controller
kill -USR1 <controller-pid>
```

The controller prints:

```text
[AEGIS] Re-arm pending; waiting for 3 seconds of stable heartbeats
```

After the stability period, the supervisor prints:

```text
[AEGIS] Explicit re-arm accepted; state MONITORING
```

Heartbeats alone do not clear `SAFE_STOP`; explicit re-arm is required.

## Verification status

| Feature | Status |
|---|---|
| Separate QNX processes | QNX-target runtime demonstrated |
| Named-channel IPC and 500 ms heartbeats | QNX-target runtime demonstrated |
| Controller termination timeout and SAFE_STOP | QNX-target runtime demonstrated |
| SIGSTOP heartbeat interruption | QNX-target runtime demonstrated |
| Controller restart and SIGUSR1 re-arm | QNX-target runtime demonstrated |
| Stale/duplicate sequence rejection | Implemented and build-verified; final target rerun pending |
| Deadline CLI fault mode | Implemented and build-verified; final target rerun pending |
| Crash CLI fault mode | Implemented and build-verified; final target rerun pending |
| Freeze CLI fault mode | Implemented and build-verified; final target rerun pending |
| Terminal monitor and event history | Implemented and build-verified; final target rerun pending |

The runtime rows above refer to the core implementation that was demonstrated
on the VirtualBox target. They do not claim that each newly added mode has been
executed on the target unless that final run is recorded separately.

An application-reported 7 ms detection observation is a single run result,
not a statistical guarantee or certified real-time result.

The current project has not recorded a complete automated target test suite,
and no runtime claim should be made beyond observations actually executed.

## Limitations

- No graphical interface.
- No persistent event database.
- Event history is in memory and limited to the most recent events.
- The VirtualBox VM result is not a physical robot or medical-device test.
- No hard real-time, safety certification, or maximum-response claim is made.
- `SIGSTOP` and the CLI freeze mode leave the process alive but unable to
  send heartbeats; they do not simulate actuator behavior.
- Event history is process-local and is lost when the supervisor exits.
- The deadline, stale, and new monitoring output require final target reruns
  before they are described as demonstrated.
- No public demo video or automated QNX target test suite is included.

## Repository files

- [main.c](/C:/Projects/AEGIS_RT/main.c): controller and CLI fault modes.
- [supervisor.c](/C:/Projects/AEGIS_RT/supervisor.c): supervisor, monitor,
  event history, and recovery logic.
- [aegis_protocol.h](/C:/Projects/AEGIS_RT/aegis_protocol.h): protocol and constants.
- [build.ps1](/C:/Projects/AEGIS_RT/build.ps1): strict QNX build automation.
- [deploy.ps1](/C:/Projects/AEGIS_RT/deploy.ps1): interactive SCP deployment.
- [DEMO_SCRIPT.md](/C:/Projects/AEGIS_RT/DEMO_SCRIPT.md): reproducible demo sequence.
- [bridge/bridge.c](/C:/Projects/AEGIS_RT/bridge/bridge.c): loopback-only QNX telemetry and control adapter.
- [ui/](/C:/Projects/AEGIS_RT/ui): local browser command-centre assets.
- [aegis_prd.txt](/C:/Projects/AEGIS_RT/aegis_prd.txt): original requirements reference.

The old [src/main.c](/C:/Projects/AEGIS_RT/src/main.c) is an explicitly marked
placeholder and is not an authoritative executable.

## Demo workflow

Use [DEMO_SCRIPT.md](/C:/Projects/AEGIS_RT/DEMO_SCRIPT.md) for the
recommended 90–120-second recording.

## Browser command centre

The browser interface is a presentation adapter and is not in the
controller-supervisor safety path. It binds only to `127.0.0.1:8088` on the
QNX target and receives supervisor state through QNX named-channel IPC.

The adapter exposes a read-only loopback telemetry endpoint plus fixed,
validated process actions. It cannot change the supervisor's safety state,
execute arbitrary shell commands, or expose the target listener outside the
loopback interface.

Start the supervisor, controller, and bridge:

```sh
/tmp/supervisor
/tmp/controller
/tmp/aegis_bridge
```

Open a local browser using SSH local forwarding:

```powershell
ssh -m hmac-sha2-512 -L 8088:127.0.0.1:8088 root@192.168.56.101
```

Then open:

```text
http://127.0.0.1:8088/
```

The browser assets are served by the bridge from `/tmp/aegis-ui`. The bridge
requires `-lsocket` only for loopback HTTP presentation.

Supported browser actions:

| Action | OS effect |
|---|---|
| TERMINATE CONTROLLER | `SIGTERM` to the reported controller PID |
| FREEZE CONTROLLER | `SIGSTOP` to the reported controller PID |
| RESUME CONTROLLER | `SIGCONT` to the reported controller PID |
| RESTART CONTROLLER | Fixed spawn of `/tmp/controller` |
| REQUEST RE-ARM | `SIGUSR1` to the reported controller PID |

The browser never declares re-arm successful. It waits for subsequent
supervisor telemetry and displays the supervisor's actual state.

## Submission description

AEGIS RT is a QNX SDP 8.0 engineering demonstrator with an independent safety
supervisor for a simulated robot controller. It uses QNX named message channels,
monotonic receive timeouts, heartbeat sequence validation, and separate
controller/supervisor processes to detect failures and latch a simulated
`SAFE_STOP` state. Recovery requires explicit re-arming after stable
heartbeats. The project demonstrates process separation and deterministic
heartbeat supervision without claiming certified safety, physical actuator
control, or real-world deployment.

## Technical highlights

- QNX-native `name_attach()` / `name_open()` IPC.
- 500 ms heartbeat generation and 1.5-second receive deadline.
- Monotonic timing and sequence validation.
- Independent supervisor-owned safe state.
- Latched SAFE_STOP with explicit SIGUSR1 recovery.
- Four controller fault modes and in-process terminal event history.
