#include "esp32_client.h"
#include "circular_buffer.h"
#include "fota_config.h"
#include "fota_storage.h"
#include <stdio.h>
#include <string.h>

//this file handles communication and downloading.

#define CMD_BUF_SIZE 256U
#define IPD_PREFIX   "+IPD,"

static uint32_t ipd_remaining = 0U;
static uint8_t ipd_prefix_matched = 0U;
static uint32_t ipd_last_watchdog_kick = 0U;
/* Keep protocol workspaces out of the small bootloader stack. */
static char http_request_workspace[FOTA_HTTP_REQUEST_MAX];
static char http_header_workspace[FOTA_HTTP_HEADER_MAX];
static char redirect_path_workspace[FOTA_URL_MAX];

static int wait_any(const char *a, const char *b, const char *c, uint32_t timeout)
{
    char window[64] = {0}; size_t used = 0U; uint32_t start = get_tick(), last_kick = start;
    while ((uint32_t)(get_tick() - start) < timeout) {
        uint32_t now = get_tick();
        if ((uint32_t)(now - last_kick) >= 20U) { fota_storage_refresh_watchdog(); last_kick = now; }
        int ch = buffer_read(ESP32_PORT);
        if (buffer_overflowed(ESP32_PORT)) return -1;
        if (ch < 0) continue;
        if (used < sizeof(window) - 1U) window[used++] = (char)ch;
        else { memmove(window, window + 1, sizeof(window) - 2U); window[sizeof(window) - 2U] = (char)ch; }
        window[used] = '\0';
        if (a && strstr(window, a)) return 1;
        if (b && strstr(window, b)) return 2;
        if (c && strstr(window, c)) return 3;
    }
    return 0;
}

static int at_command(const char *cmd, uint32_t timeout)
{
    buffer_clear(ESP32_PORT);
    buffer_send_string(cmd, ESP32_PORT);
    return (wait_any("OK\r\n", "ERROR", "FAIL", timeout) == 1) ? 0 : -1;
}

int esp32_client_test(void) { return at_command("AT\r\n", FOTA_AT_TIMEOUT_MS); }

int esp32_client_connect_wifi(const char *ssid, const char *password)
{
    char cmd[CMD_BUF_SIZE]; int n, r;
    if (!ssid || !password || !*ssid) return -1;
    if (esp32_client_test() != 0) return -2;
    if (at_command("ATE0\r\n", FOTA_AT_TIMEOUT_MS) != 0) return -3;
    if (at_command("AT+CWMODE=1\r\n", FOTA_AT_TIMEOUT_MS) != 0) return -4;
    if (at_command("AT+CIPMUX=0\r\n", FOTA_AT_TIMEOUT_MS) != 0) return -5;
    if (at_command("AT+CIPDINFO=0\r\n", FOTA_AT_TIMEOUT_MS) != 0) return -6;
    n = snprintf(cmd, sizeof(cmd), "AT+CWJAP=\"%s\",\"%s\"\r\n", ssid, password);
    if (n < 0 || (size_t)n >= sizeof(cmd)) return -7;
    buffer_clear(ESP32_PORT); buffer_send_string(cmd, ESP32_PORT);
    r = wait_any("WIFI GOT IP", "ERROR", "FAIL", FOTA_WIFI_TIMEOUT_MS);
    if (r != 1) return -8;
    if (wait_any("OK\r\n", "ERROR", "FAIL", 8000U) != 1) return -9;
    return 0;
}

int esp32_client_connect_server(const char *hostname, uint16_t port)
{
    char cmd[CMD_BUF_SIZE]; int n, r;
    if (!hostname || !*hostname || port == 0U) return -1;
    n = snprintf(cmd, sizeof(cmd), "AT+CIPSTART=\"SSL\",\"%s\",%u\r\n", hostname, (unsigned)port);
    if (n < 0 || (size_t)n >= sizeof(cmd)) return -2;
    buffer_clear(ESP32_PORT); ipd_remaining = 0U; ipd_prefix_matched = 0U;
    ipd_last_watchdog_kick = get_tick();
    buffer_send_string(cmd, ESP32_PORT);
    r = wait_any("OK\r\n", "ALREADY CONNECTED", "ERROR", FOTA_TLS_TIMEOUT_MS);
    return (r == 1 || r == 2) ? 0 : -3;
}

int esp32_client_send_http(const char *request)
{
    char cmd[CMD_BUF_SIZE]; size_t len; int n;
    if (!request) return -1;
    len = strlen(request);
    if (len == 0U || len > 65535U) return -2;
    n = snprintf(cmd, sizeof(cmd), "AT+CIPSEND=%lu\r\n", (unsigned long)len);
    if (n < 0 || (size_t)n >= sizeof(cmd)) return -3;
    buffer_clear(ESP32_PORT); buffer_send_string(cmd, ESP32_PORT);
    if (wait_any(">", "ERROR", "FAIL", 8000U) != 1) return -4;
    buffer_send_string(request, ESP32_PORT);
    if (wait_any("SEND OK", "ERROR", "FAIL", FOTA_SEND_TIMEOUT_MS) != 1) return -5;
    return 0;
}

/* Reads exactly one byte from an ESP-AT +IPD payload, transparently skipping
 * AT text between frames. CIPDINFO=0 makes the framing +IPD,<length>: . */
static int ipd_get_byte(uint8_t *out, uint32_t timeout_ms)
{
    static const char prefix[] = IPD_PREFIX;
    uint32_t start = get_tick();
    if (!out) return -1;
    while ((uint32_t)(get_tick() - start) < timeout_ms) {
        uint32_t now = get_tick();
        if ((uint32_t)(now - ipd_last_watchdog_kick) >= 10U) { fota_storage_refresh_watchdog(); ipd_last_watchdog_kick = now; }
        int ch;
        if (buffer_overflowed(ESP32_PORT)) return -1;
        if (ipd_remaining != 0U) {
            ch = buffer_read(ESP32_PORT);
            if (ch < 0) continue;
            *out = (uint8_t)ch; --ipd_remaining; return 1;
        }
        ch = buffer_read(ESP32_PORT);
        if (ch < 0) continue;
        if ((char)ch == prefix[ipd_prefix_matched]) {
            ++ipd_prefix_matched;
            if (ipd_prefix_matched == (uint8_t)(sizeof(prefix) - 1U)) {
                uint32_t length = 0U; uint8_t digits = 0U; ipd_prefix_matched = 0U;
                for (;;) {
                    int d = buffer_read(ESP32_PORT);
                    if (d < 0) {
                        if ((uint32_t)(get_tick() - start) >= timeout_ms) return 0;
                        continue;
                    }
                    if (d == ':') break;
                    if (d < '0' || d > '9' || digits >= 9U) return -1;
                    length = (length * 10U) + (uint32_t)(d - '0'); ++digits;
                }
                if (digits == 0U || length == 0U || length > 65535U) return -1;
                ipd_remaining = length;
            }
        } else {
            ipd_prefix_matched = ((char)ch == prefix[0]) ? 1U : 0U;
        }
    }
    return 0;
}

static int read_http_header(char *header, uint32_t capacity)
{
    uint32_t used = 0U; uint8_t c; uint32_t matched = 0U;
    static const char endmark[] = "\r\n\r\n";
    if (!header || capacity < 8U) return -1;
    while (used < capacity - 1U) {
        int r = ipd_get_byte(&c, FOTA_HTTP_TIMEOUT_MS);
        if (r != 1) return -2;
        header[used++] = (char)c; header[used] = '\0';
        if (c == (uint8_t)endmark[matched]) {
            if (++matched == 4U) return (int)used;
        } else matched = (c == '\r') ? 1U : 0U;
    }
    return -3;
}

static int ascii_equal_nocase(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0U; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + ('a' - 'A'));
        if (y >= 'A' && y <= 'Z') y = (char)(y + ('a' - 'A'));
        if (x != y) return 0;
    }
    return 1;
}

static const char *header_value(const char *headers, const char *name)
{
    const char *p = strstr(headers, "\r\n"); size_t n = strlen(name);
    if (!p) return 0;
    p += 2;
    while (*p) {
        const char *e = strstr(p, "\r\n");
        if (!e || e == p) break;
        if ((size_t)(e - p) > n && ascii_equal_nocase(p, name, n) && p[n] == ':') {
            const char *v = p + n + 1;
            while (*v == ' ' || *v == '\t') ++v;
            return v;
        }
        p = e + 2;
    }
    return 0;
}

static int parse_status(const char *headers)
{
    int status = 0;
    if (sscanf(headers, "HTTP/%*u.%*u %d", &status) != 1) return -1;
    return status;
}

static int parse_content_length(const char *headers, uint32_t *length)
{
    const char *v = header_value(headers, "Content-Length");
    uint32_t n = 0U; uint8_t digits = 0U;
    if (!v || !length) return -1;
    while (*v >= '0' && *v <= '9') { n = n * 10U + (uint32_t)(*v - '0'); ++v; ++digits; }
    if (!digits || (*v != '\r' && *v != '\n' && *v != ';') || n == 0U) return -2;
    *length = n; return 0;
}

static int extract_redirect(const char *headers, char *path, size_t path_capacity)
{
    const char *v = header_value(headers, "Location");
    const char *host_start, *path_start; size_t host_len, path_len;
    static const char scheme[] = "https://";
    if (!v || !path) return -1;
    if (strncmp(v, scheme, sizeof(scheme) - 1U) != 0) return -2;
    host_start = v + sizeof(scheme) - 1U;
    path_start = strchr(host_start, '/');
    if (!path_start) return -3;
    host_len = (size_t)(path_start - host_start);
    if (host_len != strlen(FOTA_RELEASE_HOST) || strncmp(host_start, FOTA_RELEASE_HOST, host_len) != 0) return -4;
    path_len = 0U;
    while (path_start[path_len] && path_start[path_len] != '\r' && path_start[path_len] != '\n' && path_start[path_len] != ' ')
        ++path_len;
    if (path_len == 0U || path_len >= path_capacity) return -5;
    memcpy(path, path_start, path_len); path[path_len] = '\0';
    return 0;
}

static void close_current_connection(void)
{
    /* The server may already have closed it because the request uses Connection: close. */
    int r = wait_any("CLOSED", 0, 0, 300U);
    if (r == 1) { ipd_remaining = 0U; ipd_prefix_matched = 0U; return; }
    buffer_send_string("AT+CIPCLOSE\r\n", ESP32_PORT);
    (void)wait_any("CLOSED", "OK\r\n", "ERROR", 3000U);
    ipd_remaining = 0U; ipd_prefix_matched = 0U;
}

int esp32_client_download_asset(const char *github_path, uint8_t *destination, uint32_t capacity, uint32_t *downloaded_size)
{
    char *request = http_request_workspace;
    char *headers = http_header_workspace;
    char *redirect_path = redirect_path_workspace;
    uint32_t body_length, i; int n, rc, status; uint8_t byte;
    const char *te;
    if (!github_path || github_path[0] != '/' || !destination || !downloaded_size || capacity == 0U) return -1;
    *downloaded_size = 0U;

    rc = esp32_client_connect_server(FOTA_GITHUB_HOST, FOTA_GITHUB_PORT);
    if (rc != 0) return -10 + rc;
    n = snprintf(request, FOTA_HTTP_REQUEST_MAX,
        "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: STM32-FOTA\r\nAccept: application/octet-stream\r\nConnection: close\r\n\r\n",
        github_path, FOTA_GITHUB_HOST);
    if (n < 0 || (size_t)n >= FOTA_HTTP_REQUEST_MAX) return -20;
    if (esp32_client_send_http(request) != 0) return -21;
    rc = read_http_header(headers, FOTA_HTTP_HEADER_MAX);
    if (rc < 0) return -22;
    status = parse_status(headers);
    if (status != 302 && status != 301 && status != 303 && status != 307 && status != 308) return -23;
    if (extract_redirect(headers, redirect_path, FOTA_URL_MAX) != 0) return -24;
    close_current_connection();

    rc = esp32_client_connect_server(FOTA_RELEASE_HOST, 443U);
    if (rc != 0) return -30 + rc;
    n = snprintf(request, FOTA_HTTP_REQUEST_MAX,
        "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: STM32-FOTA\r\nAccept: application/octet-stream\r\nConnection: close\r\n\r\n",
        redirect_path, FOTA_RELEASE_HOST);
    if (n < 0 || (size_t)n >= FOTA_HTTP_REQUEST_MAX) return -40;
    if (esp32_client_send_http(request) != 0) return -41;
    rc = read_http_header(headers, FOTA_HTTP_HEADER_MAX);
    if (rc < 0) return -42;
    status = parse_status(headers);
    if (status != 200) return -43;
    te = header_value(headers, "Transfer-Encoding");
    if (te && ascii_equal_nocase(te, "chunked", 7U)) return -44; /* Explicitly reject unsupported chunk framing. */
    if (parse_content_length(headers, &body_length) != 0) return -45;
    if (body_length > capacity) return -46;

    for (i = 0U; i < body_length; ++i) {
        rc = ipd_get_byte(&byte, FOTA_HTTP_TIMEOUT_MS);
        if (rc != 1) return -47;
        destination[i] = byte;
    }
    *downloaded_size = body_length;
    close_current_connection();
    return 0;
}
