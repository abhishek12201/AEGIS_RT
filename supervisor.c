
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>

#include "aegis_protocol.h"

struct aegis_event {
    uint64_t timestamp_ns;
    enum aegis_event_type type;
};

static struct aegis_event event_history[AEGIS_EVENT_HISTORY_SIZE];
static unsigned int event_history_count;
static unsigned int event_history_next;
static uint32_t valid_heartbeat_count;
static uint32_t rejected_heartbeat_count;
static uint32_t timeout_count;
static uint32_t safe_stop_count;
static uint64_t last_detection_latency_ns;
static uint32_t active_controller_pid;

static const char *event_name(enum aegis_event_type type)
{
    switch (type) {
    case AEGIS_EVENT_SUPERVISOR_START:
        return "SUPERVISOR START";
    case AEGIS_EVENT_CONTROLLER_CONNECTED:
        return "CONTROLLER CONNECTED";
    case AEGIS_EVENT_HEARTBEAT_ACCEPTED:
        return "HEARTBEAT ACCEPTED";
    case AEGIS_EVENT_HEARTBEAT_REJECTED:
        return "HEARTBEAT REJECTED";
    case AEGIS_EVENT_TIMEOUT:
        return "HEARTBEAT TIMEOUT";
    case AEGIS_EVENT_SAFE_STOP:
        return "SAFE_STOP LATCHED";
    case AEGIS_EVENT_SESSION_RESTART:
        return "CONTROLLER SESSION RESTART";
    case AEGIS_EVENT_REARM_REQUESTED:
        return "RE-ARM REQUESTED";
    case AEGIS_EVENT_REARM_ACCEPTED:
        return "RE-ARM ACCEPTED";
    case AEGIS_EVENT_REARM_REJECTED:
        return "RE-ARM REJECTED";
    default:
        return "UNKNOWN EVENT";
    }
}

static void record_event(enum aegis_event_type type, uint64_t timestamp_ns)
{
    unsigned int slot = event_history_next;

    event_history[slot].timestamp_ns = timestamp_ns;
    event_history[slot].type = type;
    event_history_next = (event_history_next + 1) % AEGIS_EVENT_HISTORY_SIZE;
    if (event_history_count < AEGIS_EVENT_HISTORY_SIZE)
        ++event_history_count;
}

static void print_event_history(void)
{
    unsigned int index;
    unsigned int oldest =
        event_history_count == AEGIS_EVENT_HISTORY_SIZE ?
        event_history_next : 0;

    printf("[AEGIS] Recent events:\n");
    for (index = 0; index < event_history_count; ++index) {
        unsigned int slot =
            (oldest + index) % AEGIS_EVENT_HISTORY_SIZE;
        unsigned long long timestamp_ms =
            (unsigned long long)(event_history[slot].timestamp_ns /
                                 UINT64_C(1000000));
        printf("  %llu ms  %s\n",
               timestamp_ms,
               event_name(event_history[slot].type));
    }
}

static void print_monitor_status(uint32_t last_sequence,
                                 uint64_t last_valid_heartbeat_ns,
                                 uint64_t now_ns,
                                 int safe_stop,
                                 int controller_connected)
{
    uint64_t heartbeat_age_ns =
        now_ns >= last_valid_heartbeat_ns ?
        now_ns - last_valid_heartbeat_ns : 0;

    printf("\n============================================================\n");
    printf(" AEGIS RT - INDEPENDENT SAFETY SUPERVISOR\n");
    printf("============================================================\n");
    printf(" Controller: %s\n",
           controller_connected ? "CONNECTED" : "NOT CONNECTED");
    printf(" Safety state: %s\n",
           safe_stop ? "SAFE_STOP" : "MONITORING");
    printf(" Heartbeat timeout: 1500 ms\n");
    printf(" Heartbeat sequence: %u\n", last_sequence);
    printf(" Heartbeat age: %llu ms\n",
           (unsigned long long)(heartbeat_age_ns / UINT64_C(1000000)));
    printf(" Accepted: %u  Rejected: %u  Timeouts: %u  Safe stops: %u\n",
           valid_heartbeat_count, rejected_heartbeat_count,
           timeout_count, safe_stop_count);
    print_event_history();
    printf("============================================================\n");
}

static void fill_telemetry(aegis_telemetry_reply_t *telemetry,
                           uint64_t now_ns,
                           int safe_stop,
                           int controller_connected,
                           int recovery_in_progress,
                           uint32_t last_sequence,
                           uint64_t last_valid_heartbeat_ns,
                           uint64_t active_session_id)
{
    unsigned int index;
    unsigned int oldest =
        event_history_count == AEGIS_EVENT_HISTORY_SIZE ?
        event_history_next : 0;

    telemetry->state = safe_stop ?
                      AEGIS_STATE_SAFE_STOP : AEGIS_STATE_MONITORING;
    telemetry->controller_connected = controller_connected ? 1 : 0;
    telemetry->safe_stop = safe_stop ? 1 : 0;
    telemetry->rearm_in_progress = recovery_in_progress ? 1 : 0;
    telemetry->heartbeat_age_ns =
        now_ns >= last_valid_heartbeat_ns ?
        now_ns - last_valid_heartbeat_ns : 0;
    telemetry->last_valid_heartbeat_ns = last_valid_heartbeat_ns;
    telemetry->detection_latency_ns = last_detection_latency_ns;
    telemetry->last_sequence = last_sequence;
    telemetry->controller_session_id_low =
        (uint32_t)(active_session_id & UINT64_C(0xffffffff));
    telemetry->controller_session_id_high =
        (uint32_t)(active_session_id >> 32);
    telemetry->controller_pid = active_controller_pid;
    telemetry->accepted_count = valid_heartbeat_count;
    telemetry->rejected_count = rejected_heartbeat_count;
    telemetry->timeout_count = timeout_count;
    telemetry->safe_stop_count = safe_stop_count;
    telemetry->event_count = event_history_count;

    for (index = 0; index < event_history_count; ++index) {
        unsigned int slot =
            (oldest + index) % AEGIS_EVENT_HISTORY_SIZE;
        telemetry->events[index].timestamp_ns =
            event_history[slot].timestamp_ns;
        telemetry->events[index].type =
            (uint32_t)event_history[slot].type;
    }
}

static int monotonic_time_ns(uint64_t *now_ns)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        return -1;

    *now_ns = (uint64_t)now.tv_sec * UINT64_C(1000000000) +
              (uint64_t)now.tv_nsec;
    return 0;
}

static void latch_safe_stop(uint64_t last_heartbeat_ns, uint64_t now_ns)
{
    uint64_t elapsed_ns = now_ns >= last_heartbeat_ns ?
                          now_ns - last_heartbeat_ns : 0;
    uint64_t detection_latency_ns =
        elapsed_ns > AEGIS_HEARTBEAT_TIMEOUT_NS ?
        elapsed_ns - AEGIS_HEARTBEAT_TIMEOUT_NS : 0;
    last_detection_latency_ns = detection_latency_ns;

    printf("[AEGIS] HEARTBEAT TIMEOUT; detection latency: %llu ms\n",
           (unsigned long long)(detection_latency_ns / UINT64_C(1000000)));
    printf("[AEGIS] ROBOT STATE: SAFE_STOP (latched)\n");
    ++timeout_count;
    ++safe_stop_count;
    record_event(AEGIS_EVENT_TIMEOUT, now_ns);
    record_event(AEGIS_EVENT_SAFE_STOP, now_ns);
}

static int heartbeat_timed_out(uint64_t now_ns, uint64_t last_heartbeat_ns)
{
    return now_ns < last_heartbeat_ns ||
           now_ns - last_heartbeat_ns >= AEGIS_HEARTBEAT_TIMEOUT_NS;
}

int main(void)
{
    name_attach_t *attach;
    union {
        aegis_request_t request;
        struct _pulse pulse;
    } incoming;
    aegis_reply_t reply;
    struct _msg_info info;
    uint64_t last_valid_heartbeat_ns;
    uint64_t now_ns;
    uint64_t recovery_start_ns = 0;
    uint64_t remaining_ns;
    uint64_t active_session_id = 0;
    uint32_t last_sequence = 0;
    int recovery_in_progress = 0;
    int have_heartbeat = 0;
    int safe_stop = 0;
    rcvid_t rcvid;

    printf("[AEGIS] Supervisor starting on QNX...\n");
    printf("============================================================\n");
    printf(" AEGIS RT - INDEPENDENT SAFETY SUPERVISOR\n");
    printf("============================================================\n");
    printf("[AEGIS] Safety state: MONITORING\n");
    printf("[AEGIS] Heartbeat timeout: 1500 ms\n");

    attach = name_attach(NULL, AEGIS_SUPERVISOR_NAME, 0);
    if (attach == NULL) {
        perror("[AEGIS] name_attach failed");
        return EXIT_FAILURE;
    }

    printf("[AEGIS] IPC channel registered: %s\n", AEGIS_SUPERVISOR_NAME);
    printf("[AEGIS] State: waiting for first heartbeat (1.5 s startup deadline)\n");

    if (monotonic_time_ns(&last_valid_heartbeat_ns) == -1) {
        perror("[AEGIS] clock_gettime failed");
        (void)name_detach(attach, 0);
        return EXIT_FAILURE;
    }
    record_event(AEGIS_EVENT_SUPERVISOR_START, last_valid_heartbeat_ns);
    print_monitor_status(last_sequence, last_valid_heartbeat_ns,
                         last_valid_heartbeat_ns, safe_stop, 0);

    while (1) {
        if (!safe_stop) {
            if (monotonic_time_ns(&now_ns) == -1) {
                perror("[AEGIS] clock_gettime failed");
                break;
            }

            if (heartbeat_timed_out(now_ns, last_valid_heartbeat_ns)) {
                safe_stop = 1;
                recovery_in_progress = 0;
                latch_safe_stop(last_valid_heartbeat_ns, now_ns);
                print_monitor_status(last_sequence, last_valid_heartbeat_ns,
                                     now_ns, safe_stop, active_session_id != 0);
                continue;
            }

            remaining_ns = AEGIS_HEARTBEAT_TIMEOUT_NS -
                           (now_ns - last_valid_heartbeat_ns);
            if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE,
                             NULL, &remaining_ns, NULL) == -1) {
                perror("[AEGIS] TimerTimeout failed");
                break;
            }
        }

        rcvid = MsgReceive(attach->chid, &incoming, sizeof(incoming), &info);

        if (rcvid == -1) {
            if (errno == ETIMEDOUT && !safe_stop) {
                if (monotonic_time_ns(&now_ns) == -1) {
                    perror("[AEGIS] clock_gettime failed");
                    break;
                }

                safe_stop = 1;
                latch_safe_stop(last_valid_heartbeat_ns, now_ns);
                print_monitor_status(last_sequence, last_valid_heartbeat_ns,
                                     now_ns, safe_stop, active_session_id != 0);
            } else if (errno != ETIMEDOUT) {
                perror("[AEGIS] MsgReceive failed");
                break;
            }
            continue;
        }

        if (rcvid == 0) {
            if (incoming.pulse.code == _PULSE_CODE_DISCONNECT &&
                ConnectDetach(incoming.pulse.scoid) == -1 && errno != ESRCH) {
                perror("[AEGIS] ConnectDetach failed");
            }
            continue;
        }

        if (monotonic_time_ns(&now_ns) == -1) {
            perror("[AEGIS] clock_gettime failed");
            break;
        }

        if (info.msglen != sizeof(incoming.request) ||
            (incoming.request.type != AEGIS_MSG_HEARTBEAT &&
             incoming.request.type != AEGIS_MSG_REARM &&
             incoming.request.type != AEGIS_MSG_TELEMETRY) ||
            (incoming.request.type != AEGIS_MSG_TELEMETRY &&
             incoming.request.session_id == 0) ||
            (incoming.request.type != AEGIS_MSG_TELEMETRY &&
             incoming.request.sequence == 0)) {
            fprintf(stderr, "[AEGIS] Rejected malformed heartbeat request\n");
            ++rejected_heartbeat_count;
            record_event(AEGIS_EVENT_HEARTBEAT_REJECTED, now_ns);
            if (MsgError(rcvid, EINVAL) == -1)
                perror("[AEGIS] MsgError failed");
            continue;
        }

        if (incoming.request.type == AEGIS_MSG_TELEMETRY) {
            aegis_telemetry_reply_t telemetry;
            int telemetry_controller_connected =
                active_session_id != 0 &&
                now_ns >= last_valid_heartbeat_ns &&
                now_ns - last_valid_heartbeat_ns <
                AEGIS_HEARTBEAT_TIMEOUT_NS;
            (void)memset(&telemetry, 0, sizeof(telemetry));
            fill_telemetry(&telemetry, now_ns, safe_stop,
                           telemetry_controller_connected, recovery_in_progress,
                           last_sequence, last_valid_heartbeat_ns,
                           active_session_id);
            if (MsgReply(rcvid, EOK, &telemetry, sizeof(telemetry)) == -1)
                perror("[AEGIS] MsgReply failed");
            continue;
        }

        if (incoming.request.session_id != active_session_id) {
            if (active_session_id != 0 && !safe_stop) {
                safe_stop = 1;
                recovery_in_progress = 0;
                ++safe_stop_count;
                record_event(AEGIS_EVENT_SESSION_RESTART, now_ns);
                record_event(AEGIS_EVENT_SAFE_STOP, now_ns);
                printf("[AEGIS] Controller session changed; SAFE_STOP latched\n");
            } else if (active_session_id != 0) {
                recovery_in_progress = 0;
                record_event(AEGIS_EVENT_SESSION_RESTART, now_ns);
            }
            active_session_id = incoming.request.session_id;
            active_controller_pid = incoming.request.pid;
            last_sequence = 0;
            have_heartbeat = 0;
            printf("[AEGIS] Controller session established\n");
            record_event(AEGIS_EVENT_CONTROLLER_CONNECTED, now_ns);
            print_monitor_status(last_sequence, last_valid_heartbeat_ns,
                                 now_ns, safe_stop, 1);
        }

        if (incoming.request.sequence <= last_sequence) {
            fprintf(stderr, "[AEGIS] Rejected stale heartbeat request\n");
            ++rejected_heartbeat_count;
            record_event(AEGIS_EVENT_HEARTBEAT_REJECTED, now_ns);
            if (MsgError(rcvid, EINVAL) == -1)
                perror("[AEGIS] MsgError failed");
            continue;
        }

        if (!safe_stop &&
            heartbeat_timed_out(now_ns, last_valid_heartbeat_ns)) {
            safe_stop = 1;
            recovery_in_progress = 0;
            latch_safe_stop(last_valid_heartbeat_ns, now_ns);
            print_monitor_status(last_sequence, last_valid_heartbeat_ns,
                                 now_ns, safe_stop, active_session_id != 0);
        }

        last_sequence = incoming.request.sequence;
        ++valid_heartbeat_count;
        record_event(AEGIS_EVENT_HEARTBEAT_ACCEPTED, now_ns);
        if (safe_stop) {
            if (!recovery_in_progress ||
                now_ns < last_valid_heartbeat_ns ||
                now_ns - last_valid_heartbeat_ns > AEGIS_REARM_MAX_GAP_NS) {
                recovery_start_ns = now_ns;
                recovery_in_progress = 1;
            }
        } else if (!have_heartbeat) {
            printf("[AEGIS] First valid heartbeat received; state MONITORING\n");
            have_heartbeat = 1;
        }
        last_valid_heartbeat_ns = now_ns;

        reply.rearm_result = AEGIS_REARM_RESULT_NONE;
        if (incoming.request.type == AEGIS_MSG_REARM) {
            record_event(AEGIS_EVENT_REARM_REQUESTED, now_ns);
            if (!safe_stop) {
                reply.rearm_result = AEGIS_REARM_RESULT_NOT_REQUIRED;
                record_event(AEGIS_EVENT_REARM_REJECTED, now_ns);
            } else if (recovery_in_progress &&
                       now_ns >= recovery_start_ns &&
                       now_ns - recovery_start_ns >=
                       AEGIS_REARM_STABILITY_NS) {
                safe_stop = 0;
                recovery_in_progress = 0;
                have_heartbeat = 1;
                reply.rearm_result = AEGIS_REARM_RESULT_ACCEPTED;
                record_event(AEGIS_EVENT_REARM_ACCEPTED, now_ns);
                printf("[AEGIS] Explicit re-arm accepted; state MONITORING\n");
                print_monitor_status(last_sequence, last_valid_heartbeat_ns,
                                     now_ns, safe_stop, 1);
            } else {
                reply.rearm_result = AEGIS_REARM_RESULT_WAITING;
                record_event(AEGIS_EVENT_REARM_REJECTED, now_ns);
            }
        }

        if (!safe_stop) {
            printf("[AEGIS] %s #%u received\n",
                   incoming.request.type == AEGIS_MSG_REARM ?
                   "Re-arm request" : "Heartbeat",
                   last_sequence);
        } else {
            printf("[AEGIS] %s #%u received; SAFE_STOP remains latched\n",
                   incoming.request.type == AEGIS_MSG_REARM ?
                   "Re-arm request" : "Heartbeat",
                   last_sequence);
        }

        reply.state = safe_stop ? AEGIS_STATE_SAFE_STOP : AEGIS_STATE_MONITORING;
        reply.last_sequence = last_sequence;
        if (MsgReply(rcvid, EOK, &reply, sizeof(reply)) == -1) {
            perror("[AEGIS] MsgReply failed");
        }
    }

    if (name_detach(attach, 0) == -1)
        perror("[AEGIS] name_detach failed");
    return EXIT_FAILURE;
}
