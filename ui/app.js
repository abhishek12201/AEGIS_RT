const eventNames = {
  0: "SUPERVISOR STARTED",
  1: "CONTROLLER CONNECTED",
  2: "HEARTBEAT ACCEPTED",
  3: "HEARTBEAT REJECTED",
  4: "HEARTBEAT TIMEOUT",
  5: "SAFE_STOP LATCHED",
  6: "CONTROLLER RESTARTED",
  7: "RE-ARM REQUESTED",
  8: "MONITORING RESTORED",
  9: "RE-ARM REJECTED"
};

const $ = (id) => document.getElementById(id);
let latestTelemetry = null;
let lastHeartbeatSequence = null;
let lastTimelineSignature = "";
let lastTelemetryTime = 0;
let recoverySeen = false;

function formatMs(ns) {
  if (ns === null || ns === undefined) return "N/A";
  return `${Math.max(0, Math.round(Number(ns) / 1000000)).toLocaleString()} ms`;
}

function setText(id, value) {
  $(id).textContent = value;
}

function updateClock() {
  $("liveClock").textContent = new Intl.DateTimeFormat("en-GB", {
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
    hour12: false
  }).format(new Date());
}

function renderTimeline(events) {
  if (!events || events.length === 0) {
    $("eventTimeline").innerHTML = '<div class="timeline-empty">Waiting for supervisor events</div>';
    return;
  }

  const signature = events.map((event) =>
    `${event.timestamp_ns}:${event.type}`).join("|");
  if (signature === lastTimelineSignature) return;
  lastTimelineSignature = signature;

  const items = events.slice().reverse().map((event) => {
    const name = eventNames[event.type] || "UNKNOWN EVENT";
    const ageMs = latestTelemetry
      ? Math.max(0, latestTelemetry.last_valid_heartbeat_ns -
          Number(event.timestamp_ns))
      : 0;
    let style = "";
    if ([4, 5, 3, 9].includes(event.type)) style = " danger";
    if ([8, 2, 1].includes(event.type)) style = " success";
    if ([7, 6].includes(event.type)) style = " warning";
    return `<div class="timeline-item${style}">
      <span class="timeline-time">${Number(event.timestamp_ns / 1000000).toLocaleString()} ms</span>
      <span>${name}</span>
    </div>`;
  }).join("");
  $("eventTimeline").innerHTML = items;
}

function setButtonsEnabled(telemetry) {
  const connected = telemetry && telemetry.connected;
  const pid = telemetry && telemetry.controller_pid;
  document.querySelectorAll("[data-action]").forEach((button) => {
    const action = button.dataset.action;
    if (action === "restart") {
      button.disabled = !connected;
    } else {
      button.disabled = !connected || !pid;
    }
  });
}

function renderTelemetry(data) {
  latestTelemetry = data;
  lastTelemetryTime = Date.now();
  const stale = false;
  const controllerConnected = data.controller_connected === 1;
  const state = data.safe_stop === 1 ? "SAFE_STOP"
    : data.state === 0 ? "MONITORING"
    : "CONNECTION LOST";

  const panel = $("safetyPanel");
  panel.className = "safety-panel";
  if (state === "MONITORING") panel.classList.add("monitoring");
  if (state === "SAFE_STOP") panel.classList.add("safe-stop");
  if (state === "CONNECTION LOST") panel.classList.add("connection-lost");

  setText("safetyState", state);
  setText("stateCaption", state === "MONITORING"
    ? "Supervisor reports valid heartbeat traffic"
    : state === "SAFE_STOP"
      ? "Latched safety state — explicit re-arm required"
      : "Supervisor connection is unavailable");

  setText("supervisorStatus", "ACTIVE");
  setText("supervisorNodeStatus", "ACTIVE");
  $("supervisorNode").className = "process-node connected";

  setText("controllerStatus", controllerConnected ? "CONNECTED" : "DISCONNECTED");
  $("controllerNode").className = `process-node ${controllerConnected ? "connected" : "disconnected"}`;

  setText("controllerPid", controllerConnected && data.controller_pid
    ? String(data.controller_pid) : "N/A");

  setText("architectureSequence",
    data.last_sequence !== undefined ? String(data.last_sequence) : "N/A");
  setText("architectureAge", formatMs(data.heartbeat_age_ns));
  setText("metricSequence",
    data.last_sequence !== undefined ? String(data.last_sequence) : "N/A");
  setText("metricAge", formatMs(data.heartbeat_age_ns));
  setText("metricLatency",
    data.detection_latency_ns !== undefined && data.detection_latency_ns !== 0
      ? formatMs(data.detection_latency_ns) : "N/A");
  setText("metricAccepted", data.accepted_count ?? "N/A");
  setText("metricRejected", data.rejected_count ?? "N/A");
  setText("metricTimeouts", data.timeout_count ?? "N/A");
  setText("metricSafeStops", data.safe_stop_count ?? "N/A");
  setText("sampleAge", "Updated now");

  $("ipcBadge").className =
    `connection-badge ${controllerConnected ? "connected" : "lost"}`;
  setText("ipcBadge", controllerConnected ? "IPC CONNECTED" : "IPC INTERRUPTED");
  setText("ipcText", controllerConnected ? "CONNECTED" : "INTERRUPTED");

  if (controllerConnected &&
      Number(data.heartbeat_age_ns) < 1500000000 &&
      (lastHeartbeatSequence === null ||
       data.last_sequence !== lastHeartbeatSequence)) {
    animateHeartbeat();
  }
  lastHeartbeatSequence = data.last_sequence;

  renderTimeline(data.events);
  renderRecovery(data);
  setButtonsEnabled(data);
}

function animateHeartbeat() {
  $("heartbeatTrack").classList.add("active");
  $("routePulse").classList.add("active");
  $("heartbeatArrow").classList.remove("active");
  document.querySelector(".ipc-route").classList.add("active");
  window.setTimeout(() => {
    $("heartbeatTrack").classList.remove("active");
    document.querySelector(".ipc-route").classList.remove("active");
  }, 420);
}

function renderRecovery(data) {
  const steps = ["stepReconnect", "stepStable", "stepWait", "stepRearm", "stepMonitoring"];
  steps.forEach((id) => {
    $(id).className = "recovery-step";
  });

  if (data.safe_stop === 1) {
    recoverySeen = true;
    $("stepReconnect").className = "recovery-step complete";
    $("stepStable").className = data.rearm_in_progress
      ? "recovery-step active" : "recovery-step";
    $("stepWait").className = data.rearm_in_progress
      ? "recovery-step active" : "recovery-step";
    setText("qualificationStatus", data.rearm_in_progress
      ? "Stable-heartbeat qualification is controlled by the supervisor"
      : "SAFE_STOP latched — restart and stable heartbeats are required");
  } else if (recoverySeen) {
    steps.forEach((id) => $(id).className = "recovery-step complete");
    setText("qualificationStatus", "Supervisor reports MONITORING");
  } else {
    setText("qualificationStatus", "No recovery in progress");
  }
}

function renderDisconnected() {
  latestTelemetry = null;
  const panel = $("safetyPanel");
  panel.className = "safety-panel connection-lost";
  setText("safetyState", "CONNECTION LOST");
  setText("stateCaption", "Cannot receive supervisor telemetry");
  setText("supervisorStatus", "UNAVAILABLE");
  setText("supervisorNodeStatus", "UNAVAILABLE");
  setText("controllerStatus", "UNKNOWN");
  setText("controllerPid", "N/A");
  setText("ipcBadge", "IPC LOST");
  $("ipcBadge").className = "connection-badge lost";
  setText("ipcText", "CONNECTION LOST");
  $("heartbeatTrack").classList.remove("active");
  document.querySelector(".ipc-route").classList.remove("active");
  document.querySelectorAll("[data-action]").forEach((button) => button.disabled = true);
}

async function pollTelemetry() {
  try {
    const response = await fetch("/api/telemetry", { cache: "no-store" });
    if (!response.ok) throw new Error(`Telemetry HTTP ${response.status}`);
    renderTelemetry(await response.json());
  } catch (_error) {
    renderDisconnected();
  }
}

async function performAction(action, pid) {
  const body = pid ? { action, pid } : { action };
  const response = await fetch("/api/action", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body)
  });
  const result = await response.json();
  setText("actionNote", result.accepted
    ? `${action.toUpperCase()} accepted: ${result.detail}`
    : `${action.toUpperCase()} rejected: ${result.detail}`);
}

const confirmationActions = new Set(["terminate", "freeze"]);
document.querySelectorAll("[data-action]").forEach((button) => {
  button.addEventListener("click", () => {
    const action = button.dataset.action;
    if (!latestTelemetry) return;

    if (confirmationActions.has(action)) {
      const title = action === "terminate"
        ? "Terminate the controller process?"
        : "Freeze the controller process?";
      setText("dialogTitle", title);
      setText("dialogDescription",
        `PID ${latestTelemetry.controller_pid} will receive a ${action === "terminate" ? "SIGTERM" : "SIGSTOP"} signal.`);
      $("confirmationDialog").showModal();
      $("dialogConfirm").dataset.action = action;
      return;
    }

    performAction(action, latestTelemetry.controller_pid);
  });
});

$("dialogConfirm").addEventListener("click", (event) => {
  event.preventDefault();
  const action = event.currentTarget.dataset.action;
  $("confirmationDialog").close("confirm");
  if (latestTelemetry)
    performAction(action, latestTelemetry.controller_pid);
});

$("clearTimeline").addEventListener("click", () => {
  $("eventTimeline").innerHTML =
    '<div class="timeline-empty">Timeline view cleared — live supervisor events remain in progress</div>';
  lastTimelineSignature = "";
});

setInterval(updateClock, 1000);
updateClock();
setInterval(pollTelemetry, 500);
setInterval(() => {
  if (lastTelemetryTime > 0 &&
      Date.now() - lastTelemetryTime > 2500 &&
      latestTelemetry !== null) {
    renderDisconnected();
  }
}, 1000);
pollTelemetry();
