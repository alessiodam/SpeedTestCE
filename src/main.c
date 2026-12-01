#include <lwip.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ui.h>

#define LIST_HOST "c.speedtest.net"
#define LIST_PATH "/speedtest-servers-static.php"
#define LIST_ATTEMPTS 2
#define LIST_TIMEOUT 30000u
#define SERVER_TIMEOUT 10000u
#define HELLO_TIMEOUT 15000u
#define PING_TIMEOUT 10000u
#define PROBE_TIMEOUT 3000u
#define REPLY_TIMEOUT 30000u
#define MAX_SERVERS 10
#define PROBE_SERVERS 5
#define PROBE_PINGS 3
#define PINGS 10
#define TEST_MS 10000u
#define SPEED_UPDATE_MS 500u
#define DOWNLOAD_CHUNK 16384u
#define UPLOAD_CHUNK 8192u
#define WRITE_CHUNK 1024u
#define NET_POLL_MS 250u

#define LOG_LINES 16
#define LOG_COLS 39
#define LOG_LINE_H 8
#define LOG_VIEW_LINES 10
#define RESULT_SIZE 24
#define SERVER_SIZE 64
#define STATUS_SIZE 48
#define NAME_COLUMN 72
#define REFRESH_MS 250u
#define IDLE_MS 50

enum { ROW_PING, ROW_DOWNLOAD, ROW_UPLOAD, ROWS };
enum { MODE_BUSY, MODE_IDLE, MODE_FAILED };
enum { CHOICE_NONE, CHOICE_AGAIN, CHOICE_QUIT };

struct server
{
    char host[64];
    uint16_t port;
    char name[24];
    char sponsor[28];
    char country[20];
};

struct log_line
{
    char text[LOG_COLS + 1];
    const ui_style_t *style;
};

static const ui_style_t style_ok = {.c[UI_NORMAL] = {0, UI_OK, 0, 0}};
static const ui_style_t style_err = {.c[UI_NORMAL] = {0, UI_DANGER, 0, 0}};
static const ui_style_t style_dim = {.c[UI_NORMAL] = {0, UI_MUTED, 0, 0}};
static const ui_style_t style_accent = {.c[UI_NORMAL] = {0, UI_ACCENT, 0, 0}};

static const char *const row_names[ROWS] = {"Ping", "Download", "Upload"};
static const int result_widths[2] = {NAME_COLUMN, UI_FILL};
static const int status_widths[2] = {UI_AUTO, UI_FILL};
static const char *const busy_keys[UI_SOFTKEYS] = {NULL, NULL, NULL, NULL, "Cancel"};
static const char *const idle_keys[UI_SOFTKEYS] = {NULL, NULL, NULL, NULL, "Quit"};

static struct server servers[MAX_SERVERS];
static uint8_t server_count;
static struct server best;
static char http_buf[6144];
static uint8_t io_buf[2048];
static bool cancelled;
static uint32_t t_origin;
static uint32_t last_net_poll;
static bool seen_link, seen_ip;

static struct log_line log_lines[LOG_LINES];
static uint8_t log_count;
static char last_msg[LOG_COLS + 1];
static uint8_t last_repeat;
static ui_scroll_t log_scroll;
static bool log_follow;

static char results_text[ROWS][RESULT_SIZE];
static char server_text[SERVER_SIZE];
static char status_text[STATUS_SIZE];
static const ui_style_t *status_style;
static uint32_t bar_ms;
static uint8_t mode, choice;
static bool focus_button;
static uint32_t last_show;

static uint32_t now(void)
{
    return lwip_now_ms();
}

static void results(void)
{
    uint8_t row;

    ui_panel_begin(NULL);
    ui_columns(2, result_widths);
    for (row = 0; row < ROWS; row++)
    {
        ui_label(row_names[row]);
        ui_label(results_text[row]);
    }
    ui_columns(1, NULL);
    if (server_text[0])
    {
        ui_next_style(&style_dim);
        ui_label(server_text);
    }
    ui_panel_end();
}

static void status_row(void)
{
    ui_columns(mode == MODE_FAILED ? 1 : 2, status_widths);
    if (mode == MODE_BUSY)
        ui_spinner();
    else if (mode == MODE_IDLE)
    {
        if (focus_button)
            ui_focus_here();
        focus_button = false;
        if (ui_button("Run again"))
            choice = CHOICE_AGAIN;
    }
    ui_next_style(status_style);
    ui_label(status_text);
    ui_columns(1, NULL);
}

static void log_view(void)
{
    int pitch = LOG_LINE_H + ui_metrics.gap;
    int view = LOG_VIEW_LINES * pitch - ui_metrics.gap;
    int content = log_count * pitch - ui_metrics.gap;
    uint8_t i;

    if (log_follow)
        log_scroll.y = content > view ? content - view : 0;
    log_follow = false;
    ui_scroll_begin(&log_scroll, view);
    for (i = 0; i < log_count; i++)
    {
        ui_height(LOG_LINE_H);
        ui_next_style(log_lines[i].style);
        ui_label(log_lines[i].text);
    }
    ui_scroll_end();
}

static void screen(void)
{
    int key = ui_softkeys(mode == MODE_BUSY ? busy_keys : idle_keys);

    ui_titlebar("SpeedTestCE", "lwIP-CE");
    results();
    status_row();
    ui_progress(bar_ms, TEST_MS);
    log_view();
    if (key == UI_F5 || ui_key_pressed(sk_Clear))
    {
        if (mode == MODE_BUSY)
            cancelled = true;
        else
            choice = CHOICE_QUIT;
    }
    else if (mode == MODE_IDLE && ui_key_pressed(sk_Enter))
        choice = CHOICE_AGAIN;
}

static void show(void)
{
    screen();
    ui_wake(0);
    ui_frame();
    last_show = now();
}

static void log_add(const char *msg, const ui_style_t *style)
{
    uint32_t t = now() - t_origin;
    unsigned long seconds = t / 1000u, tenths = t % 1000u / 100u;
    struct log_line *line;

    log_follow = true;
    if (log_count && strncmp(msg, last_msg, LOG_COLS) == 0)
    {
        line = &log_lines[log_count - 1];
        snprintf(line->text, sizeof line->text, "%3lu.%lu %.28s x%u", seconds, tenths, msg, ++last_repeat);
        return;
    }
    strncpy(last_msg, msg, LOG_COLS);
    last_repeat = 1;
    if (log_count == LOG_LINES)
    {
        memmove(&log_lines[0], &log_lines[1], sizeof log_lines[0] * (LOG_LINES - 1));
        log_count--;
    }
    line = &log_lines[log_count++];
    snprintf(line->text, sizeof line->text, "%3lu.%lu %s", seconds, tenths, msg);
    line->style = style;
}

static void set_status(const char *text, const ui_style_t *style)
{
    strncpy(status_text, text, sizeof status_text - 1);
    status_style = style;
}

static const char *status_name(lwip_status_t st)
{
    switch (st)
    {
    case LWIP_STATUS_WAITING_SERVICES:
        return "socket: waiting for DHCP/DNS/SNTP";
    case LWIP_STATUS_RESOLVING:
        return "socket: resolving name";
    case LWIP_STATUS_CONNECTING:
        return "socket: connecting";
    case LWIP_STATUS_CONNECTED:
        return "socket: connected";
    case LWIP_STATUS_CLOSING:
        return "socket: closing";
    case LWIP_STATUS_CLOSED:
        return "socket: closed";
    case LWIP_STATUS_RESET:
        return "socket: reset by peer";
    case LWIP_STATUS_ERROR:
        return "socket: error";
    default:
        return NULL;
    }
}

static void on_socket_event(struct lwip_socket *s, lwip_socket_event_type_t type, const void *data, void *arg)
{
    char buf[48];

    (void)s;
    (void)arg;
    if (type == LWIP_SOCKET_EV_STATE_CHANGE)
    {
        const char *name = status_name(((const lwip_socket_state_data_t *)data)->current);
        if (name)
            log_add(name, &style_ok);
    }
    else if (type == LWIP_SOCKET_EV_ERROR)
    {
        const lwip_socket_error_data_t *e = data;
        snprintf(buf, sizeof buf, "socket error %d (raw %d)", e->err, e->raw_error);
        log_add(buf, &style_err);
    }
}

static void poll_network(void)
{
    lwip_netif_info_t info;
    char buf[48];

    if (now() - last_net_poll < NET_POLL_MS)
        return;
    last_net_poll = now();
    if (!lwip_default_netif_info(&info))
        return;
    if (info.link_up && !seen_link)
    {
        seen_link = true;
        log_add("network interface link up", &style_ok);
    }
    if (info.has_ipv4 && !seen_ip)
    {
        seen_ip = true;
        snprintf(buf, sizeof buf, "IP %u.%u.%u.%u gw %u.%u.%u.%u", info.ipv4_addr[0], info.ipv4_addr[1], info.ipv4_addr[2], info.ipv4_addr[3],
                 info.ipv4_gateway[0], info.ipv4_gateway[1], info.ipv4_gateway[2], info.ipv4_gateway[3]);
        log_add(buf, &style_ok);
    }
}

static bool pump(void)
{
    lwip_service_events();
    poll_network();
    ui_listen();
    if (now() - last_show >= REFRESH_MS)
        show();
    return !cancelled;
}

static uint32_t kbps(uint32_t bytes, uint32_t ms)
{
    return ms ? bytes * 8u / ms : 0;
}

static void format_speed(char *out, uint32_t bytes, uint32_t ms)
{
    uint32_t rate = kbps(bytes, ms);
    snprintf(out, RESULT_SIZE, "%lu.%02lu Mbps", (unsigned long)(rate / 1000u), (unsigned long)(rate % 1000u / 10u));
}

static void log_heap(const char *tag)
{
    struct mem_accounting_stats st;
    char buf[48];

    if (!mem_get_stats(&st))
        return;
    snprintf(buf, sizeof buf, "%s heap %lu/%lu ring %lu", tag, (unsigned long)st.heap_used,
             (unsigned long)st.heap_limit, (unsigned long)st.socket_ring_used);
    log_add(buf, &style_dim);
}

static void log_speed(const char *what, uint32_t bytes, uint32_t ms)
{
    char buf[48];

    snprintf(buf, sizeof buf, "%s %lu B in %lu ms = %lu kbit/s", what, (unsigned long)bytes, (unsigned long)ms, (unsigned long)kbps(bytes, ms));
    log_add(buf, &style_ok);
}

static struct lwip_socket *sock_open(const char *host, uint16_t port, uint32_t timeout)
{
    struct lwip_socket *s = lwip_socket_create(LWIP_SOCKET_TCP, LWIP_NETIF_EXT, NULL, timeout);
    uint32_t start = now(), elapsed;
    char buf[48];

    if (!s)
    {
        log_add("socket create failed", &style_err);
        return NULL;
    }
    lwip_socket_on_event(s, LWIP_SOCKET_EVENTF_ALL, on_socket_event, NULL);
    snprintf(buf, sizeof buf, "connect %s:%u", host, port);
    log_add(buf, NULL);
    if (lwip_socket_connect(s, host, port) != LWIP_OK)
    {
        log_add("connect refused by stack", &style_err);
        lwip_socket_destroy(s);
        return NULL;
    }
    while (lwip_socket_status(s) != LWIP_STATUS_CONNECTED)
    {
        if (!pump() || !lwip_socket_is_active(s) || now() - start > timeout)
        {
            lwip_socket_abort(s);
            lwip_socket_destroy(s);
            return NULL;
        }
    }
    elapsed = now() - start;
    snprintf(buf, sizeof buf, "connected in %lu.%lu s", (unsigned long)(elapsed / 1000u), (unsigned long)(elapsed % 1000u / 100u));
    log_add(buf, &style_ok);
    log_heap("connected:");
    return s;
}

static void sock_close(struct lwip_socket *s)
{
    if (!s)
        return;
    lwip_socket_close(s);
    lwip_socket_destroy(s);
}

static bool sock_write_all(struct lwip_socket *s, const uint8_t *data, size_t len)
{
    while (len)
    {
        size_t n = len > WRITE_CHUNK ? WRITE_CHUNK : len;
        lwip_error_t e = lwip_socket_write(s, data, n);
        if (e == LWIP_OK)
        {
            data += n;
            len -= n;
        }
        else if (e != LWIP_ERR_MEM)
            return false;
        if (!pump() || !lwip_socket_is_active(s))
            return false;
    }
    return true;
}

static int sock_read_line(struct lwip_socket *s, char *line, size_t cap, uint32_t timeout)
{
    size_t len = 0;
    uint32_t start = now();

    while (now() - start < timeout)
    {
        uint8_t c;
        if (lwip_socket_available(s) && lwip_socket_read(s, &c, 1) == 1)
        {
            if (c == '\n')
            {
                line[len] = 0;
                return (int)len;
            }
            if (len + 1 < cap)
                line[len++] = (char)c;
            continue;
        }
        if (!pump() || !lwip_socket_is_active(s))
            return -1;
    }
    return -1;
}

static size_t http_get(const char *host, const char *path, char *out, size_t cap)
{
    struct lwip_socket *s = sock_open(host, 80, LIST_TIMEOUT);
    size_t len = 0, first_line = 0;
    uint32_t start = now();
    char line[48];

    if (!s)
        return 0;
    snprintf(out, cap, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: SpeedTestCE\r\nConnection: close\r\n\r\n", path, host);
    log_add("HTTP GET server list", NULL);
    if (!sock_write_all(s, (const uint8_t *)out, strlen(out)))
    {
        sock_close(s);
        return 0;
    }
    while (now() - start < LIST_TIMEOUT)
    {
        size_t avail = lwip_socket_available(s);
        if (avail && len + 1 < cap)
        {
            if (avail > cap - 1 - len)
                avail = cap - 1 - len;
            len += lwip_socket_read(s, (uint8_t *)out + len, avail);
            continue;
        }
        if (!lwip_socket_is_active(s) || len + 1 >= cap || !pump())
            break;
    }
    out[len] = 0;
    sock_close(s);
    while (first_line < 28 && first_line < len && out[first_line] != '\r' && out[first_line] != '\n')
        first_line++;
    snprintf(line, sizeof line, "%u B: %.*s", (unsigned)len, (int)first_line, out);
    log_add(line, len ? NULL : &style_err);
    return len;
}

static bool http_ok(const char *response, const char **body)
{
    return strncmp(response, "HTTP/1.", 7) == 0 && strncmp(response + 9, "200", 3) == 0 &&
           (*body = strstr(response, "\r\n\r\n")) != NULL;
}

static bool xml_attr(const char *tag, const char *end, const char *name, char *out, size_t cap)
{
    char key[16];
    const char *p;
    size_t n = 0;

    snprintf(key, sizeof key, " %s=\"", name);
    p = strstr(tag, key);
    if (!p || p > end)
        return false;
    p += strlen(key);
    while (p < end && *p != '"' && n + 1 < cap)
        out[n++] = *p++;
    out[n] = 0;
    return true;
}

static void parse_servers(const char *xml)
{
    const char *p = xml;

    server_count = 0;
    while (server_count < MAX_SERVERS && (p = strstr(p, "<server ")) != NULL)
    {
        const char *end = strchr(p, '>');
        struct server *sv = &servers[server_count];
        char *colon;

        if (!end)
            break;
        if (xml_attr(p, end, "host", sv->host, sizeof sv->host))
        {
            colon = strrchr(sv->host, ':');
            sv->port = 8080;
            if (colon)
            {
                *colon = 0;
                sv->port = (uint16_t)strtoul(colon + 1, NULL, 10);
            }
            if (!xml_attr(p, end, "name", sv->name, sizeof sv->name))
                sv->name[0] = 0;
            if (!xml_attr(p, end, "sponsor", sv->sponsor, sizeof sv->sponsor))
                sv->sponsor[0] = 0;
            if (!xml_attr(p, end, "country", sv->country, sizeof sv->country))
                sv->country[0] = 0;
            server_count++;
        }
        p = end;
    }
}

static void fetch_servers(void)
{
    const char *body;
    uint8_t attempt;
    char msg[40];

    server_count = 0;
    for (attempt = 1; attempt <= LIST_ATTEMPTS && !server_count && !cancelled; attempt++)
    {
        snprintf(msg, sizeof msg, "Getting servers (%u/%u)...", attempt, LIST_ATTEMPTS);
        set_status(msg, &style_dim);
        if (http_get(LIST_HOST, LIST_PATH, http_buf, sizeof http_buf) && http_ok(http_buf, &body))
            parse_servers(body + 4);
    }
    snprintf(msg, sizeof msg, "%u servers received", server_count);
    log_add(msg, server_count ? &style_ok : &style_err);
}

static bool hello(struct lwip_socket *s)
{
    char line[64];
    bool ok = sock_write_all(s, (const uint8_t *)"HI\n", 3) &&
              sock_read_line(s, line, sizeof line, HELLO_TIMEOUT) > 0 &&
              strncmp(line, "HELLO", 5) == 0;

    if (ok)
        log_add(line, &style_ok);
    return ok;
}

static int32_t ping_once(struct lwip_socket *s, uint32_t timeout)
{
    char cmd[32];
    char line[64];
    uint32_t t = now();

    snprintf(cmd, sizeof cmd, "PING %lu\n", (unsigned long)t);
    if (!sock_write_all(s, (const uint8_t *)cmd, strlen(cmd)))
        return -1;
    if (sock_read_line(s, line, sizeof line, timeout) < 0 || strncmp(line, "PONG", 4) != 0)
        return -1;
    return (int32_t)(now() - t);
}

static uint32_t probe(const struct server *sv)
{
    struct lwip_socket *s = sock_open(sv->host, sv->port, SERVER_TIMEOUT);
    uint32_t latency = UINT32_MAX;
    uint8_t k;

    if (s && hello(s))
        for (k = 0; k < PROBE_PINGS; k++)
        {
            int32_t rtt = ping_once(s, PROBE_TIMEOUT);
            if (rtt >= 0 && (uint32_t)rtt < latency)
                latency = (uint32_t)rtt;
        }
    sock_close(s);
    return latency;
}

static bool pick_server(void)
{
    uint8_t count = server_count < PROBE_SERVERS ? server_count : PROBE_SERVERS, i;
    uint32_t lowest = UINT32_MAX;
    char msg[48];

    for (i = 0; i < count && !cancelled; i++)
    {
        uint32_t latency;
        snprintf(msg, sizeof msg, "Probing %u/%u: %s", i + 1, count, servers[i].sponsor);
        set_status(msg, &style_dim);
        log_add(msg, &style_accent);
        latency = probe(&servers[i]);
        snprintf(msg, sizeof msg, "  latency %ld ms", latency == UINT32_MAX ? -1L : (long)latency);
        log_add(msg, latency == UINT32_MAX ? &style_err : NULL);
        if (latency < lowest)
        {
            lowest = latency;
            best = servers[i];
        }
    }
    return !cancelled && lowest != UINT32_MAX;
}

static bool measure_ping(struct lwip_socket *s)
{
    uint32_t sum = 0, jitter = 0;
    int32_t prev = -1;
    uint8_t ok = 0, k;
    char buf[40];

    for (k = 0; k < PINGS; k++)
    {
        int32_t rtt = ping_once(s, PING_TIMEOUT);
        if (rtt < 0)
            continue;
        snprintf(buf, sizeof buf, "PING %u: %ld ms", k + 1, (long)rtt);
        log_add(buf, NULL);
        sum += (uint32_t)rtt;
        if (prev >= 0)
            jitter += (uint32_t)(rtt > prev ? rtt - prev : prev - rtt);
        prev = rtt;
        ok++;
    }
    if (!ok)
        return false;
    snprintf(results_text[ROW_PING], RESULT_SIZE, "%lu ms, jitter %lu ms", (unsigned long)(sum / ok),
             (unsigned long)(ok > 1 ? jitter / (ok - 1u) : 0));
    return true;
}

static bool drain(struct lwip_socket *s, uint32_t pending)
{
    uint32_t start = now();

    while (pending && now() - start < REPLY_TIMEOUT)
    {
        size_t avail = lwip_socket_available(s);
        if (avail)
        {
            size_t n = lwip_socket_read(s, io_buf, avail > sizeof io_buf ? sizeof io_buf : avail);
            pending = n >= pending ? 0 : pending - n;
        }
        else if (!pump() || !lwip_socket_is_active(s))
            return false;
    }
    return !pending;
}

static bool measure_download(struct lwip_socket *s)
{
    uint32_t start = now(), last_update = 0, total = 0, pending = 0, ms;
    char cmd[32];

    snprintf(cmd, sizeof cmd, "DOWNLOAD %lu\n", (unsigned long)DOWNLOAD_CHUNK);
    while (now() - start < TEST_MS)
    {
        size_t avail;
        if (!pending)
        {
            if (!sock_write_all(s, (const uint8_t *)cmd, strlen(cmd)))
                return false;
            log_add("DOWNLOAD 16384 requested", NULL);
            pending = DOWNLOAD_CHUNK;
        }
        avail = lwip_socket_available(s);
        if (avail)
        {
            size_t n = lwip_socket_read(s, io_buf, avail > sizeof io_buf ? sizeof io_buf : avail);
            total += n;
            pending = n >= pending ? 0 : pending - n;
        }
        else if (!pump() || !lwip_socket_is_active(s))
            return false;
        if (now() - last_update > SPEED_UPDATE_MS)
        {
            last_update = now();
            bar_ms = last_update - start;
            format_speed(results_text[ROW_DOWNLOAD], total, bar_ms);
            if (bar_ms / SPEED_UPDATE_MS % 2u == 0u)
                log_heap("rx:");
        }
    }
    ms = now() - start;
    format_speed(results_text[ROW_DOWNLOAD], total, ms);
    log_speed("download", total, ms);
    log_add("draining last download block", &style_dim);
    return drain(s, pending) && total > 0;
}

static bool measure_upload(struct lwip_socket *s)
{
    uint32_t start = now(), end = start, total = 0;
    char cmd[32], line[64];
    size_t cmd_len;

    memset(io_buf, 'A', sizeof io_buf);
    snprintf(cmd, sizeof cmd, "UPLOAD %lu 0\n", (unsigned long)UPLOAD_CHUNK);
    cmd_len = strlen(cmd);
    while (now() - start < TEST_MS)
    {
        size_t left = UPLOAD_CHUNK - cmd_len;
        if (!sock_write_all(s, (const uint8_t *)cmd, cmd_len))
            break;
        while (left)
        {
            size_t n = left > sizeof io_buf ? sizeof io_buf : left;
            if (n == left)
                io_buf[n - 1] = '\n';
            if (!sock_write_all(s, io_buf, n))
                break;
            io_buf[n - 1] = 'A';
            left -= n;
        }
        if (left || sock_read_line(s, line, sizeof line, REPLY_TIMEOUT) < 0 || strncmp(line, "OK", 2) != 0)
            break;
        log_add(line, NULL);
        total += UPLOAD_CHUNK;
        end = now();
        bar_ms = end - start;
        format_speed(results_text[ROW_UPLOAD], total, bar_ms);
    }
    log_speed("upload", total, end - start);
    return total > 0 && !cancelled;
}

static bool fail_step(const char *text)
{
    set_status(cancelled ? "Cancelled." : text, &style_err);
    return false;
}

static bool measure(struct lwip_socket *s)
{
    set_status("Measuring ping...", &style_dim);
    if (!measure_ping(s))
        return fail_step("Ping failed.");
    set_status("Testing download...", &style_dim);
    bar_ms = 0;
    if (!measure_download(s))
        return fail_step("Download failed.");
    set_status("Testing upload...", &style_dim);
    bar_ms = 0;
    if (!measure_upload(s))
        return fail_step("Upload failed.");
    return true;
}

static void run_test(void)
{
    struct lwip_socket *s;

    memset(results_text, 0, sizeof results_text);
    server_text[0] = 0;
    bar_ms = 0;
    cancelled = false;
    set_status("Getting servers...", &style_dim);
    show();
    fetch_servers();
    if (!server_count)
    {
        fail_step("No servers found.");
        return;
    }
    if (!pick_server())
    {
        fail_step("No server answered.");
        return;
    }
    snprintf(server_text, sizeof server_text, "%s, %s (%s)", best.sponsor, best.name, best.country);
    s = sock_open(best.host, best.port, SERVER_TIMEOUT);
    if (s && hello(s))
    {
        if (measure(s))
        {
            log_add("test complete", &style_ok);
            set_status("Done.", NULL);
        }
    }
    else
        fail_step("The server did not answer.");
    sock_close(s);
}

static bool run_again(void)
{
    mode = MODE_IDLE;
    choice = CHOICE_NONE;
    focus_button = true;
    while (choice == CHOICE_NONE)
    {
        lwip_service_events();
        poll_network();
        screen();
        ui_wake(IDLE_MS);
        ui_frame();
    }
    mode = MODE_BUSY;
    return choice == CHOICE_AGAIN;
}

static void fail(const char *title, const char *text)
{
    bool open = true;

    mode = MODE_FAILED;
    set_status(text, &style_err);
    while (open)
    {
        ui_message(&open, title, text);
        screen();
        ui_frame();
    }
}

int main(void)
{
    uint32_t start;
    char buf[48];

    ui_init();
    ui_frame();
    set_status("Starting lwIP-CE...", &style_dim);
    show();
    if (!lwip_start())
    {
        const char *err = lwip_get_start_errstring();
        fail("Cannot start lwIP-CE", err ? err : "lwIP-CE failed to start.");
        ui_exit();
        return 1;
    }
    t_origin = now();
    snprintf(buf, sizeof buf, "lwip_start ok, lwIP-CE %s", lwip_version_string());
    log_add(buf, &style_ok);
    set_status("Bringing the network up...", &style_dim);
    show();
    start = now();
    if (!lwip_network_up())
    {
        log_add("lwip_network_up failed", &style_err);
        fail("No network", "Network failed to start.");
        lwip_stop();
        ui_exit();
        return 1;
    }
    snprintf(buf, sizeof buf, "lwip_network_up ok (%lu ms)", (unsigned long)(now() - start));
    log_add(buf, &style_ok);

    do
        run_test();
    while (run_again());

    log_add("lwip_stop", &style_dim);
    lwip_stop();
    ui_exit();
    return 0;
}
