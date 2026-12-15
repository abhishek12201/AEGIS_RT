# AEGIS RT Demo Script

Target duration: 90–120 seconds. Record only what is visible and demonstrated
on the VirtualBox QNX target.

## Browser command-centre option

The terminal remains the primary source of evidence. For the browser version,
connect local forwarding:

```powershell
ssh -m hmac-sha2-512 -L 8088:127.0.0.1:8088 root@192.168.56.101
```

On the target, start:

```sh
/tmp/supervisor
/tmp/controller
/tmp/aegis_bridge
```

Open `http://127.0.0.1:8088/`. Record the browser only after telemetry
shows `MONITORING`, a controller PID, and accepted heartbeats. Do not show the
browser for a timeout or recovery claim unless the target bridge and supervisor
confirmed that state.

## Required setup

Build and deploy from Windows:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\deploy.ps1
```

Interactive SSH:

```sh
ssh -m hmac-sha2-512 root@192.168.56.101
chmod +x /tmp/supervisor /tmp/controller
```

Use two QNX terminal sessions. Record the supervisor terminal prominently and
keep a small view of the controller terminal.

## 1. Problem and architecture — 15 seconds

**Screen**

Show the AEGIS architecture diagram or README architecture section.

**Narration**

"A robot controller can fail while a machine is still operating. AEGIS RT
separates the controller from an independent QNX safety supervisor. The
supervisor monitors heartbeats and owns the simulated safety state."

**Claim type**

Architecture explanation.

## 2. Normal operation — 15 seconds

**Supervisor terminal**

```sh
/tmp/supervisor
```

**Controller terminal**

```sh
/tmp/controller
```

**Narration**

"The controller sends a heartbeat every 500 milliseconds through a QNX named
message channel. The supervisor acknowledges it and reports monitoring state."

**Expected output**

Only show output actually observed. Typical source-output examples are:

```text
[AEGIS] Connected to independent supervisor
[AEGIS] Heartbeat #N acknowledged; supervisor=MONITORING
```

and supervisor monitoring text containing:

```text
Safety state: MONITORING
Heartbeat timeout: 1500 ms
```

**Claim type**

Demonstrated only if both processes and acknowledgments are visible.

## 3. Independent process separation — 10 seconds

**Controller or supervisor terminal**

```sh
pidin ar | grep -E 'supervisor|controller'
```

**Narration**

"These are separate QNX processes. Supervisor timeout detection does not depend
on the controller remaining active."

**Claim type**

Demonstrated if the process list is visible.

## 4. Controller termination — 20 seconds

**Controller terminal**

```sh
pidin ar | grep controller
kill -TERM <controller-pid>
```

Alternative recorded only if TERM is not suitable:

```sh
/tmp/controller --crash
```

**Narration**

"Stopping or crashing the controller removes future heartbeats. The supervisor
waits for its independent receive deadline."

**Expected output**

```text
[AEGIS] HEARTBEAT TIMEOUT; detection latency: <observed> ms
[AEGIS] ROBOT STATE: SAFE_STOP (latched)
```

If the timeout does not appear within a few seconds, stop this segment and do
not describe it as a successful test.

**Claim type**

Demonstrated only if visible supervisor output appears.

## 5. Monitor the supervisor state — 15 seconds

**Screen**

Keep the supervisor terminal visible and highlight:

- `SAFE_STOP`.
- Heartbeat timeout threshold.
- Last heartbeat sequence.
- Rejection, timeout, and safe-stop counters.
- Recent event history.

**Narration**

"The supervisor owns the safety state. Heartbeats do not automatically clear
the latched SAFE_STOP state."

**Claim type**

Demonstrated only if the supervisor remains visible and prints those values.

## 6. Restart and recovery — 20 seconds

**Controller terminal**

```sh
/tmp/controller
```

Wait at least three seconds, then identify the new PID:

```sh
pidin ar | grep controller
kill -USR1 <controller-pid>
```

**Narration**

"Restarting creates a new controller session. It does not by itself end
SAFE_STOP. The controller sends an explicit re-arm request after stable
heartbeats."

**Expected output**

```text
[AEGIS] Re-arm pending; waiting for 3 seconds of stable heartbeats
```

When accepted:

```text
[AEGIS] Explicit re-arm accepted; state MONITORING
```

If re-arm is not accepted, show this as `WAITING` or continue after 3 seconds
of stable heartbeats. Do not present waiting as success.

**Claim type**

Demonstrated only if the accepted output is visible.

## 7. QNX engineering and closing — 15 seconds

**Narration**

"AEGIS RT uses QNX named message channels, monotonic receive timeouts, separate
processes, and explicit re-arm signaling. It shows a deterministic supervisory
pattern for a simulated system. It does not claim physical control, certified
functional safety, or guaranteed real-time performance."

**Closing**

"AEGIS RT demonstrates independent QNX safety supervision and an explicit,
latched recovery path."

## 90–120 second fallback

If re-arm fails:

1. Keep the visible healthy heartbeat and SAFE_STOP output.
2. Explain that the target build exists but explicit recovery needs a rerun.
3. End by explaining the source implementation and do not claim acceptance.

If the process list is unclear:

- Return to the architecture diagram and supervisor/controller terminal output.
- Do not claim independently verified process separation without the process
  listing or successful target observation.

## Optional fault shots

Capture only if they pass:

- `--stale`: `[AEGIS] Rejected stale heartbeat request`
- `--deadline`: timeout and `SAFE_STOP`
- `--freeze`: live controller with no heartbeat until timeout
- `--crash`: clean controller exit followed by timeout

## Suggested manual capture shots

1. Architecture or README Mermaid diagram.
2. Supervisor startup and IPC channel registration.
3. Two separate QNX processes.
4. Continuous normal heartbeat acknowledgments.
5. Controller termination or freeze command.
6. Supervisor timeout and SAFE_STOP output.
7. Detection latency exactly as printed.
8. Controller restart and session state.
9. SIGUSR1 command and accepted re-arm.
10. Final `MONITORING` state.
