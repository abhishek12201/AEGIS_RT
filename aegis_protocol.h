#ifndef AEGIS_PROTOCOL_H
#define AEGIS_PROTOCOL_H

#include <stdint.h>

#define AEGIS_SUPERVISOR_NAME "aegis_supervisor"
#define AEGIS_HEARTBEAT_PERIOD_NS UINT64_C(500000000)
#define AEGIS_HEARTBEAT_TIMEOUT_NS UINT64_C(1500000000)
#define AEGIS_REARM_MAX_GAP_NS UINT64_C(1000000000)
#define AEGIS_REARM_STABILITY_NS UINT64_C(3000000000)

enum aegis_message_type {
    AEGIS_MSG_HEARTBEAT = 1,
    AEGIS_MSG_REARM = 2,
    AEGIS_MSG_TELEMETRY = 3
};

enum aegis_supervisor_state {
    AEGIS_STATE_MONITORING = 0,
    AEGIS_STATE_SAFE_STOP = 1
};

enum aegis_rearm_result {
    AEGIS_REARM_RESULT_NONE = 0,
    AEGIS_REARM_RESULT_WAITING = 1,
    AEGIS_REARM_RESULT_ACCEPTED = 2,
    AEGIS_REARM_RESULT_NOT_REQUIRED = 3
};

typedef struct {
    uint64_t session_id;
    uint32_t type;
    uint32_t sequence;
    uint32_t pid;
    uint32_t reserved;
} aegis_request_t;

typedef struct {
    uint32_t state;
    uint32_t last_sequence;
    uint32_t rearm_result;
} aegis_reply_t;

#define AEGIS_EVENT_HISTORY_SIZE 16

enum aegis_event_type {
    AEGIS_EVENT_SUPERVISOR_START = 0,
    AEGIS_EVENT_CONTROLLER_CONNECTED = 1,
    AEGIS_EVENT_HEARTBEAT_ACCEPTED = 2,
    AEGIS_EVENT_HEARTBEAT_REJECTED = 3,
    AEGIS_EVENT_TIMEOUT = 4,
    AEGIS_EVENT_SAFE_STOP = 5,
    AEGIS_EVENT_SESSION_RESTART = 6,
    AEGIS_EVENT_REARM_REQUESTED = 7,
    AEGIS_EVENT_REARM_ACCEPTED = 8,
    AEGIS_EVENT_REARM_REJECTED = 9
};

typedef struct {
    uint64_t timestamp_ns;
    uint32_t type;
} aegis_event_t;

typedef struct {
    uint32_t state;
    uint32_t controller_connected;
    uint32_t safe_stop;
    uint32_t rearm_in_progress;
    uint64_t heartbeat_age_ns;
    uint64_t last_valid_heartbeat_ns;
    uint64_t detection_latency_ns;
    uint32_t last_sequence;
    uint32_t controller_session_id_low;
    uint32_t controller_session_id_high;
    uint32_t controller_pid;
    uint32_t accepted_count;
    uint32_t rejected_count;
    uint32_t timeout_count;
    uint32_t safe_stop_count;
    uint32_t event_count;
    aegis_event_t events[AEGIS_EVENT_HISTORY_SIZE];
} aegis_telemetry_reply_t;

#endif
