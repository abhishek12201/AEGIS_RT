
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#include "aegis_protocol.h"

static volatile sig_atomic_t rearm_requested = 0;

enum aegis_fault_mode {
    AEGIS_FAULT_NONE = 0,
    AEGIS_FAULT_CRASH,
    AEGIS_FAULT_FREEZE,
    AEGIS_FAULT_STALE,
    AEGIS_FAULT_DEADLINE
};

static void print_usage(const char *program)
{
    printf("Usage: %s [--crash|--freeze|--stale|--deadline]\n", program);
    printf("  --crash    exit after the first heartbeat acknowledgement\n");
    printf("  --freeze   stop sending heartbeats after the first acknowledgement\n");
    printf("  --stale    repeatedly send a duplicate heartbeat sequence\n");
    printf("  --deadline delay heartbeats beyond the 1.5-second supervisor timeout\n");
}

static int parse_fault_mode(int argc, char **argv,
                            enum aegis_fault_mode *mode)
{
    int index;

    *mode = AEGIS_FAULT_NONE;
    for (index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--help") == 0 ||
            strcmp(argv[index], "-h") == 0) {
            print_usage(argv[0]);
            return 1;
        }
        if (strcmp(argv[index], "--crash") == 0 &&
            *mode == AEGIS_FAULT_NONE) {
            *mode = AEGIS_FAULT_CRASH;
        } else if (strcmp(argv[index], "--freeze") == 0 &&
                   *mode == AEGIS_FAULT_NONE) {
            *mode = AEGIS_FAULT_FREEZE;
        } else if (strcmp(argv[index], "--stale") == 0 &&
                   *mode == AEGIS_FAULT_NONE) {
            *mode = AEGIS_FAULT_STALE;
        } else if (strcmp(argv[index], "--deadline") == 0 &&
                   *mode == AEGIS_FAULT_NONE) {
            *mode = AEGIS_FAULT_DEADLINE;
        } else {
            fprintf(stderr, "[AEGIS] Unknown or duplicate fault option: %s\n",
                    argv[index]);
            print_usage(argv[0]);
            return -1;
        }
    }
    return 0;
}

static void handle_rearm_signal(int signal_number)
{
    (void)signal_number;
    rearm_requested = 1;
}

static int install_rearm_handler(void)
{
    struct sigaction action;

    (void)memset(&action, 0, sizeof(action));
    action.sa_handler = handle_rearm_signal;
    if (sigemptyset(&action.sa_mask) == -1) {
        perror("[AEGIS] sigemptyset failed");
        return -1;
    }
    action.sa_flags = 0;

    if (sigaction(SIGUSR1, &action, NULL) == -1) {
        perror("[AEGIS] sigaction failed");
        return -1;
    }

    return 0;
}

static int initialize_request(aegis_request_t *request)
{
    struct timespec started;
    uint64_t started_ns;

    if (clock_gettime(CLOCK_MONOTONIC, &started) == -1) {
        perror("[AEGIS] clock_gettime failed");
        return -1;
    }

    started_ns = (uint64_t)started.tv_sec * UINT64_C(1000000000) +
                 (uint64_t)started.tv_nsec;
    request->session_id =
        started_ns ^ ((uint64_t)(uint32_t)getpid() << 32);
    if (request->session_id == 0)
        request->session_id = 1;
    request->type = AEGIS_MSG_HEARTBEAT;
    request->sequence = 0;
    request->pid = (uint32_t)getpid();
    request->reserved = 0;
    return 0;
}

static int connect_to_supervisor(void)
{
    const struct timespec retry_delay = { 0, 100000000L };
    int connection;
    int waiting_reported = 0;

    for (;;) {
        connection = name_open(AEGIS_SUPERVISOR_NAME, 0);
        if (connection != -1)
            return connection;

        if (errno != ENOENT && errno != EINTR) {
            perror("[AEGIS] name_open failed");
            return -1;
        }

        if (!waiting_reported) {
            printf("[AEGIS] Waiting for supervisor IPC channel...\n");
            waiting_reported = 1;
        }

        if (nanosleep(&retry_delay, NULL) == -1 && errno != EINTR) {
            perror("[AEGIS] nanosleep failed");
            return -1;
        }
    }
}

static int wait_for_next_heartbeat(void)
{
    struct timespec remaining = {
        (time_t)(AEGIS_HEARTBEAT_PERIOD_NS / UINT64_C(1000000000)),
        (long)(AEGIS_HEARTBEAT_PERIOD_NS % UINT64_C(1000000000))
    };

    while (nanosleep(&remaining, &remaining) == -1) {
        if (errno != EINTR) {
            perror("[AEGIS] nanosleep failed");
            return -1;
        }
    }

    return 0;
}

int main(int argc, char **argv)
{
    aegis_request_t request;
    aegis_reply_t reply;
    int connection;
    enum aegis_fault_mode fault_mode;
    int parse_result = parse_fault_mode(argc, argv, &fault_mode);
    uint32_t heartbeats_sent = 0;
    const struct timespec fault_delay = { 2, 0 };

    if (parse_result == 1)
        return EXIT_SUCCESS;
    if (parse_result == -1)
        return EXIT_FAILURE;

    printf("[AEGIS] Controller starting; heartbeat period: 500 ms\n");
    if (fault_mode != AEGIS_FAULT_NONE)
        printf("[AEGIS] Fault mode: %s\n",
               fault_mode == AEGIS_FAULT_CRASH ? "CRASH" :
               fault_mode == AEGIS_FAULT_FREEZE ? "FREEZE" :
               fault_mode == AEGIS_FAULT_STALE ? "STALE/DUPLICATE" :
               "DEADLINE");
    if (install_rearm_handler() == -1)
        return EXIT_FAILURE;
    if (initialize_request(&request) == -1)
        return EXIT_FAILURE;

    connection = connect_to_supervisor();
    if (connection == -1)
        return EXIT_FAILURE;

    printf("[AEGIS] Connected to independent supervisor\n");
    for (;;) {
        if (fault_mode == AEGIS_FAULT_STALE &&
            heartbeats_sent > 0) {
            /* Deliberately reuse the current sequence number. */
        } else if (fault_mode == AEGIS_FAULT_FREEZE &&
                   heartbeats_sent > 0) {
            printf("[AEGIS] Freeze active; heartbeat transmission suspended\n");
            for (;;) {
                if (nanosleep(&fault_delay, NULL) == -1 &&
                    errno != EINTR) {
                    perror("[AEGIS] nanosleep failed");
                    (void)name_close(connection);
                    return EXIT_FAILURE;
                }
            }
        } else if (fault_mode == AEGIS_FAULT_DEADLINE &&
                   heartbeats_sent > 0) {
            /* Increment once below, after the deadline-delay sleep. */
        } else {
            ++request.sequence;
        }

        if (fault_mode == AEGIS_FAULT_DEADLINE &&
            heartbeats_sent > 0) {
            printf("[AEGIS] Deadline fault active; waiting 2 seconds before next heartbeat\n");
            if (nanosleep(&fault_delay, NULL) == -1 && errno != EINTR) {
                perror("[AEGIS] nanosleep failed");
                (void)name_close(connection);
                return EXIT_FAILURE;
            }
            ++request.sequence;
        }

        request.type = rearm_requested ? AEGIS_MSG_REARM : AEGIS_MSG_HEARTBEAT;

        if (MsgSend(connection, &request, sizeof(request),
                    &reply, sizeof(reply)) == -1) {
            int send_error = errno;

            if (send_error == EINTR) {
                fprintf(stderr,
                        "[AEGIS] MsgSend interrupted; retrying with a new sequence\n");
                continue;
            }

            if (send_error == EBADF || send_error == ESRCH) {
                fprintf(stderr,
                        "[AEGIS] Supervisor connection lost: %s; reconnecting\n",
                        strerror(send_error));
                if (name_close(connection) == -1 && errno != EBADF)
                    perror("[AEGIS] name_close failed");
                connection = connect_to_supervisor();
                if (connection == -1)
                    return EXIT_FAILURE;
                continue;
            }

            errno = send_error;
            perror("[AEGIS] MsgSend request failed");
            (void)name_close(connection);
            return EXIT_FAILURE;
        }

        if (reply.last_sequence != request.sequence ||
            (reply.state != AEGIS_STATE_MONITORING &&
             reply.state != AEGIS_STATE_SAFE_STOP) ||
            (request.type == AEGIS_MSG_HEARTBEAT &&
             reply.rearm_result != AEGIS_REARM_RESULT_NONE) ||
            (request.type == AEGIS_MSG_REARM &&
             reply.rearm_result != AEGIS_REARM_RESULT_WAITING &&
             reply.rearm_result != AEGIS_REARM_RESULT_ACCEPTED &&
             reply.rearm_result != AEGIS_REARM_RESULT_NOT_REQUIRED) ||
            (request.type == AEGIS_MSG_REARM &&
             reply.rearm_result == AEGIS_REARM_RESULT_WAITING &&
             reply.state != AEGIS_STATE_SAFE_STOP) ||
            (request.type == AEGIS_MSG_REARM &&
             reply.rearm_result != AEGIS_REARM_RESULT_WAITING &&
             reply.state != AEGIS_STATE_MONITORING)) {
            fprintf(stderr, "[AEGIS] Invalid supervisor reply\n");
            (void)name_close(connection);
            return EXIT_FAILURE;
        }

        printf("[AEGIS] %s #%u acknowledged; supervisor=%s\n",
               request.type == AEGIS_MSG_REARM ? "Re-arm request" : "Heartbeat",
               request.sequence,
               reply.state == AEGIS_STATE_SAFE_STOP ? "SAFE_STOP" : "MONITORING");
        if (request.type == AEGIS_MSG_REARM) {
            if (reply.rearm_result == AEGIS_REARM_RESULT_ACCEPTED ||
                reply.rearm_result == AEGIS_REARM_RESULT_NOT_REQUIRED) {
                rearm_requested = 0;
                printf("[AEGIS] Re-arm request %s\n",
                       reply.rearm_result == AEGIS_REARM_RESULT_ACCEPTED ?
                       "accepted" : "not required");
            } else {
                printf("[AEGIS] Re-arm pending; waiting for 3 seconds of stable heartbeats\n");
            }
        }
        (void)fflush(stdout);

        ++heartbeats_sent;
        if (fault_mode == AEGIS_FAULT_CRASH) {
            printf("[AEGIS] Crash fault active; exiting after heartbeat #%u\n",
                   request.sequence);
            (void)name_close(connection);
            return EXIT_SUCCESS;
        }

        if (wait_for_next_heartbeat() == -1) {
            (void)name_close(connection);
            return EXIT_FAILURE;
        }
    }

    (void)name_close(connection);
    return EXIT_SUCCESS;
}
