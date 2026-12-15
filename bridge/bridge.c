#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "aegis_protocol.h"

#include <spawn.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#ifndef SHUT_WR
#define SHUT_WR 1
#endif

static int supervisor_connection = -1;

static int connect_supervisor(void)
{
    if (supervisor_connection != -1)
        return 0;

    supervisor_connection = name_open(AEGIS_SUPERVISOR_NAME, 0);
    if (supervisor_connection == -1)
        return -1;
    return 0;
}

static int get_telemetry(aegis_telemetry_reply_t *telemetry)
{
    aegis_request_t request;

    (void)memset(&request, 0, sizeof(request));
    request.type = AEGIS_MSG_TELEMETRY;

    if (connect_supervisor() == -1)
        return -1;

    if (MsgSend(supervisor_connection, &request, sizeof(request),
                telemetry, sizeof(*telemetry)) == -1)
        return -1;
    return 0;
}

static int find_static_file(const char *path, char *resolved,
                            size_t resolved_size)
{
    if (strcmp(path, "/") == 0)
        path = "/index.html";

    if (strstr(path, "..") != NULL)
        return -1;

    if (snprintf(resolved, resolved_size, "/tmp/aegis-ui%s", path) >=
        (int)resolved_size)
        return -1;

    return 0;
}

static const char *content_type(const char *path)
{
    if (strstr(path, ".css") != NULL)
        return "text/css";
    if (strstr(path, ".js") != NULL)
        return "application/javascript";
    if (strstr(path, ".svg") != NULL)
        return "image/svg+xml";
    return "text/html";
}

static void send_http(int client, int status, const char *status_text,
                      const char *content_type_value,
                      const char *body, size_t body_length)
{
    char header[512];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "Connection: close\r\n\r\n",
        status, status_text, content_type_value, body_length);
    if (header_length > 0)
        (void)send(client, header, (size_t)header_length, 0);
    if (body_length > 0)
        (void)send(client, body, body_length, 0);
}

static void send_json(int client, int status, const char *status_text,
                      const char *body)
{
    send_http(client, status, status_text, "application/json",
              body, strlen(body));
}

static void send_telemetry_json(int client)
{
    aegis_telemetry_reply_t telemetry;
    char response[8192];
    int length;
    unsigned int index;
    unsigned int event_count;
    char event_json[6144] = "";
    size_t event_length = 0;

    (void)memset(&telemetry, 0, sizeof(telemetry));
    if (get_telemetry(&telemetry) == -1) {
        send_json(client, 503, "Service Unavailable",
                  "{\"error\":\"SUPERVISOR_UNAVAILABLE\",\"connected\":false}");
        return;
    }

    event_count = telemetry.event_count;
    if (event_count > AEGIS_EVENT_HISTORY_SIZE)
        event_count = AEGIS_EVENT_HISTORY_SIZE;

    for (index = 0; index < event_count; ++index) {
        int added = snprintf(event_json + event_length,
                             sizeof(event_json) - event_length,
                             "%s{\"timestamp_ns\":%llu,\"type\":%u}",
                             index == 0 ? "" : ",",
                             (unsigned long long)telemetry.events[index].timestamp_ns,
                             telemetry.events[index].type);
        if (added < 0 ||
            (size_t)added >= sizeof(event_json) - event_length)
            break;
        event_length += (size_t)added;
    }

    length = snprintf(response, sizeof(response),
        "{"
        "\"connected\":true,"
        "\"state\":%u,"
        "\"controller_connected\":%u,"
        "\"safe_stop\":%u,"
        "\"rearm_in_progress\":%u,"
        "\"heartbeat_age_ns\":%llu,"
        "\"last_valid_heartbeat_ns\":%llu,"
        "\"detection_latency_ns\":%llu,"
        "\"last_sequence\":%u,"
        "\"controller_session_id\":\"%08x%08x\","
        "\"controller_pid\":%u,"
        "\"accepted_count\":%u,"
        "\"rejected_count\":%u,"
        "\"timeout_count\":%u,"
        "\"safe_stop_count\":%u,"
        "\"events\":[%s]"
        "}",
        telemetry.state,
        telemetry.controller_connected,
        telemetry.safe_stop,
        telemetry.rearm_in_progress,
        (unsigned long long)telemetry.heartbeat_age_ns,
        (unsigned long long)telemetry.last_valid_heartbeat_ns,
        (unsigned long long)telemetry.detection_latency_ns,
        telemetry.last_sequence,
        telemetry.controller_session_id_high,
        telemetry.controller_session_id_low,
        telemetry.controller_pid,
        telemetry.accepted_count,
        telemetry.rejected_count,
        telemetry.timeout_count,
        telemetry.safe_stop_count,
        event_json);

    if (length < 0 || (size_t)length >= sizeof(response)) {
        send_json(client, 500, "Internal Server Error",
                  "{\"error\":\"TELEMETRY_RESPONSE_TOO_LARGE\"}");
        return;
    }
    send_json(client, 200, "OK", response);
}

static int get_controller_pid_from_telemetry(uint32_t *pid)
{
    aegis_telemetry_reply_t telemetry;
    (void)memset(&telemetry, 0, sizeof(telemetry));
    if (get_telemetry(&telemetry) == -1)
        return -1;
    if (!telemetry.controller_connected ||
        telemetry.controller_pid == 0)
        return -1;
    *pid = telemetry.controller_pid;
    return 0;
}

static void send_action_result(int client, int accepted,
                               const char *action, const char *detail)
{
    char response[512];
    (void)snprintf(response, sizeof(response),
                   "{\"accepted\":%s,\"action\":\"%s\",\"detail\":\"%s\"}",
                   accepted ? "true" : "false", action, detail);
    send_json(client, accepted ? 200 : 409,
              accepted ? "OK" : "Conflict", response);
}

static void handle_action(int client, const char *body,
                          size_t body_length)
{
    char action[32];
    char requested_pid_text[32];
    unsigned long requested_pid = 0;
    uint32_t actual_pid = 0;
    int pid_index = 0;

    (void)body_length;
    (void)memset(action, 0, sizeof(action));
    (void)memset(requested_pid_text, 0, sizeof(requested_pid_text));

    if (sscanf(body, "{\"action\":\"%31[a-zA-Z_-]\",\"pid\":%31[0-9]}",
               action, requested_pid_text) == 2) {
    } else if (sscanf(body, "{\"action\":\"%31[a-zA-Z_-]\"}",
                      action) == 1) {
    } else {
        send_action_result(client, 0, "unknown", "INVALID_REQUEST");
        return;
    }

    if (requested_pid_text[0] != '\0') {
        pid_index = 1;
        requested_pid = strtoul(requested_pid_text, NULL, 10);
        if (requested_pid == 0 || requested_pid > UINT32_MAX) {
            send_action_result(client, 0, action, "INVALID_PID");
            return;
        }
    }

    if (strcmp(action, "restart") == 0) {
        pid_t child;
        char *const argv[] = {"/tmp/controller", NULL};
        char *const envp[] = {NULL};
        if (posix_spawn(&child, "/tmp/controller", NULL, NULL,
                         argv, envp) == -1) {
            send_action_result(client, 0, action, "SPAWN_FAILED");
            return;
        }
        send_action_result(client, 1, action, "CONTROLLER_RESTART_REQUESTED");
        return;
    }

    if (!pid_index) {
        send_action_result(client, 0, action, "PID_REQUIRED");
        return;
    }

    if (get_controller_pid_from_telemetry(&actual_pid) == -1) {
        send_action_result(client, 0, action,
                           "CONTROLLER_NOT_CONNECTED");
        return;
    }
    if ((uint32_t)requested_pid != actual_pid) {
        send_action_result(client, 0, action,
                           "PID_MISMATCH");
        return;
    }

    int signal_number = 0;
    if (strcmp(action, "terminate") == 0)
        signal_number = SIGTERM;
    else if (strcmp(action, "freeze") == 0)
        signal_number = SIGSTOP;
    else if (strcmp(action, "resume") == 0)
        signal_number = SIGCONT;
    else if (strcmp(action, "rearm") == 0)
        signal_number = SIGUSR1;
    else {
        send_action_result(client, 0, action, "INVALID_ACTION");
        return;
    }

    if (kill((pid_t)actual_pid, signal_number) == -1) {
        send_action_result(client, 0, action, "SIGNAL_FAILED");
        return;
    }
    send_action_result(client, 1, action, "SIGNAL_CONFIRMED");
}

static void handle_request(int client)
{
    char request[4096];
    ssize_t received = recv(client, request, sizeof(request) - 1, 0);
    char method[16];
    char path[1024];
    char protocol[16];
    char *body;
    size_t body_length = 0;

    if (received <= 0)
        return;
    request[(size_t)received] = '\0';

    if (sscanf(request, "%15s %1023s %15s",
               method, path, protocol) != 3)
        return;

    if (strcmp(method, "GET") == 0 &&
        strcmp(path, "/api/telemetry") == 0) {
        send_telemetry_json(client);
        return;
    }

    if (strcmp(method, "POST") == 0 &&
        strcmp(path, "/api/action") == 0) {
        body = strstr(request, "\r\n\r\n");
        if (body != NULL) {
            body += 4;
            body_length = strlen(body);
        }
        handle_action(client, body != NULL ? body : "{}",
                      body_length);
        return;
    }

    if (strcmp(method, "GET") == 0) {
        char resolved[1152];
        FILE *file;
        char *buffer;
        long size;

        if (find_static_file(path, resolved, sizeof(resolved)) == -1) {
            send_http(client, 403, "Forbidden", "text/plain",
                      "Forbidden", 9);
            return;
        }

        file = fopen(resolved, "rb");
        if (file == NULL) {
            send_http(client, 404, "Not Found", "text/plain",
                      "Not Found", 9);
            return;
        }
        if (fseek(file, 0, SEEK_END) != 0 ||
            (size = ftell(file)) < 0 ||
            fseek(file, 0, SEEK_SET) != 0) {
            (void)fclose(file);
            send_http(client, 500, "Internal Server Error",
                      "text/plain", "Read failed", 11);
            return;
        }
        buffer = (char *)malloc((size_t)size + 1);
        if (buffer == NULL) {
            (void)fclose(file);
            send_http(client, 500, "Internal Server Error",
                      "text/plain", "Out of memory", 13);
            return;
        }
        if (fread(buffer, 1, (size_t)size, file) != (size_t)size) {
            free(buffer);
            (void)fclose(file);
            send_http(client, 500, "Internal Server Error",
                      "text/plain", "Read failed", 11);
            return;
        }
        (void)fclose(file);
        send_http(client, 200, "OK", content_type(path),
                  buffer, (size_t)size);
        free(buffer);
        return;
    }

    send_http(client, 405, "Method Not Allowed", "text/plain",
              "Method Not Allowed", 17);
}

int main(void)
{
    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in address;
    int enabled = 1;

    if (server == -1) {
        perror("[AEGIS bridge] socket failed");
        return EXIT_FAILURE;
    }

    (void)memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(8088);

    if (setsockopt(server, SOL_SOCKET, SO_REUSEADDR,
                   &enabled, sizeof(enabled)) == -1) {
        perror("[AEGIS bridge] setsockopt failed");
        (void)close(server);
        return EXIT_FAILURE;
    }
    if (bind(server, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("[AEGIS bridge] bind failed");
        (void)close(server);
        return EXIT_FAILURE;
    }
    if (listen(server, 8) == -1) {
        perror("[AEGIS bridge] listen failed");
        (void)close(server);
        return EXIT_FAILURE;
    }

    printf("[AEGIS bridge] Loopback dashboard listening on http://127.0.0.1:8088\n");
    fflush(stdout);

    for (;;) {
        int client = accept(server, NULL, NULL);
        if (client == -1) {
            if (errno != EINTR)
                perror("[AEGIS bridge] accept failed");
            continue;
        }
        handle_request(client);
        (void)close(client);
    }
}
