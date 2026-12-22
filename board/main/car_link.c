/* car_link.c - the WiFi ELM327 adapter: join its network, open the TCP socket, and run the
 * K-line init and the polling from firmware/logic/elm327.c. NOT TESTED ON HARDWARE: not against
 * the adapter, not against the car.
 *
 * This file is only the plumbing (WiFi, socket, retry timing). Everything that understands the
 * adapter's replies is in firmware/logic/elm327.c, which is unit-tested on the Mac.
 *
 * One task:
 *   AUTO mode: look for the adapter's WiFi name. Not there: say so (the demo runs) and look
 *              again every DEMO_RESCAN_MS. There: car mode from now on.
 *   then, for ever:  join the WiFi -> open the socket -> init -> poll.
 *     When the link fails (socket closed, adapter silent, ECU silent for 3 s) everything is closed
 *     and tried again after 1, 2, 4, 8, then 15 s, with a full init each time. warn.c shows
 *     "LINK LOST" on its own from last_rx_ms; reconnect_try feeds its "RECONNECTING // TRY n".
 */
#include "platform.h"
#include "board_config.h"
#include "elm327.h"

#include <errno.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

static const char *TAG = "car";

#define BIT_GOT_IP      BIT0
#define BIT_DISCONNECT  BIT1

static car_data_t s_car;                /* what the link knows; last_rx_ms on the link's own clock */
static elm_link_t s_link;
static SemaphoreHandle_t s_mux;
static EventGroupHandle_t s_events;
static volatile car_link_presence_t s_presence = CAR_LINK_OFF;

/* the link's clock: milliseconds since power-on, never reset */
static uint32_t link_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

car_link_presence_t car_link_presence(void) { return s_presence; }

void car_link_snapshot(car_data_t *car)
{
    if (!s_mux) return;
    const uint32_t keep_now = car->now_ms;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    const uint32_t age = link_ms() - s_car.last_rx_ms;
    *car = s_car;
    xSemaphoreGive(s_mux);
    car->now_ms = keep_now;
    car->last_rx_ms = dash_now_ms() - age;      /* onto the dashboard's clock */
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_events, BIT_GOT_IP);
        xEventGroupSetBits(s_events, BIT_DISCONNECT);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupClearBits(s_events, BIT_DISCONNECT);
        xEventGroupSetBits(s_events, BIT_GOT_IP);
    }
}

static esp_err_t wifi_up(void)
{
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK) err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    if (sta && ELM_STATIC_IP[0]) {              /* an adapter with no DHCP server: fixed address on its /24 */
        esp_netif_ip_info_t ip = { 0 };
        ip.ip.addr = ipaddr_addr(ELM_STATIC_IP);
        ip.gw.addr = ipaddr_addr(ELM_IP);
        ip.netmask.addr = ipaddr_addr("255.255.255.0");
        esp_netif_dhcpc_stop(sta);
        esp_netif_set_ip_info(sta, &ip);
    }
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) return err;
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);     /* nothing is written to flash while the panel runs */
    wifi_config_t cfg = { 0 };
    strlcpy((char *)cfg.sta.ssid, ELM_WIFI_SSID, sizeof cfg.sta.ssid);
    strlcpy((char *)cfg.sta.password, ELM_WIFI_PASSWORD, sizeof cfg.sta.password);
    cfg.sta.threshold.authmode = ELM_WIFI_PASSWORD[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err == ESP_OK) esp_wifi_set_ps(WIFI_PS_NONE);       /* replies must not wait for a beacon */
    return err;
}

/* Is the adapter's network on the air? About 1.5 s. */
static bool adapter_in_range(void)
{
    wifi_scan_config_t scan = { .ssid = (uint8_t *)ELM_WIFI_SSID, .scan_type = WIFI_SCAN_TYPE_ACTIVE,
                                .scan_time = { .active = { .min = 60, .max = 110 } } };
    uint16_t n = 0;
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) return false;
    esp_wifi_scan_get_ap_num(&n);
    esp_wifi_clear_ap_list();
    return n > 0;
}

static bool wifi_join(void)
{
    if (xEventGroupGetBits(s_events) & BIT_GOT_IP) return true;
    xEventGroupClearBits(s_events, BIT_DISCONNECT);
    if (esp_wifi_connect() != ESP_OK) return false;
    EventBits_t b = xEventGroupWaitBits(s_events, BIT_GOT_IP | BIT_DISCONNECT, pdFALSE, pdFALSE,
                                        pdMS_TO_TICKS(ELM_WIFI_JOIN_TIMEOUT_MS));
    if (b & BIT_GOT_IP) { ESP_LOGI(TAG, "joined \"%s\"", ELM_WIFI_SSID); return true; }
    ESP_LOGW(TAG, "could not join \"%s\"", ELM_WIFI_SSID);
    esp_wifi_disconnect();
    return false;
}

static int tcp_open(void)
{
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(ELM_PORT) };
    if (inet_pton(AF_INET, ELM_IP, &to.sin_addr) != 1) return -1;
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -1;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    if (connect(fd, (struct sockaddr *)&to, sizeof to) != 0 && errno != EINPROGRESS) { close(fd); return -1; }
    fd_set w;
    FD_ZERO(&w);
    FD_SET(fd, &w);
    struct timeval tv = { .tv_sec = ELM_TCP_CONNECT_TIMEOUT_MS / 1000, .tv_usec = (ELM_TCP_CONNECT_TIMEOUT_MS % 1000) * 1000 };
    int err = 0;
    socklen_t len = sizeof err;
    if (select(fd + 1, NULL, &w, NULL, &tv) != 1 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* One connection: init, then poll until something gives. Returns true if the ECU was reached. */
static bool session(int fd)
{
    bool reached = false, told_clone = false;
    uint32_t last_stats = link_ms(), previous_good = 0;
    char buf[128];

    xSemaphoreTake(s_mux, portMAX_DELAY);
    elm_link_start(&s_link, &s_car, link_ms());
    xSemaphoreGive(s_mux);

    for (;;) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
        const char *tx = elm_link_poll(&s_link, &s_car, link_ms());
        const elm_link_state_t state = elm_link_state(&s_link);
        if (state == ELM_LINK_POLL && !reached) {
            reached = true;
            last_stats = link_ms();
            previous_good = s_link.good;
            s_car.reconnect_try = 0;
            ESP_LOGI(TAG, "ECU answers: %s, K-line setting %d, values offered 0x%03x", s_link.version, s_link.profile, s_car.supported);
        }
        xSemaphoreGive(s_mux);

        if (s_link.clone_suspect && !told_clone) {
            told_clone = true;
            ESP_LOGE(TAG, "the adapter answered \"?\" to ATIB / ATIIA / ATSW: it is not a real ELM327 v1.5 "
                          "and cannot do the Toyota K-line init (docs/parts-2026-11-25.md)");
        }
        if (state == ELM_LINK_FAILED) {
            ESP_LOGW(TAG, "link failed: %s (last reply: %s)", elm_fail_name(s_link.fail), elm_kind_name(s_link.last_error));
            return reached;
        }
        if (tx) {
            size_t n = strlen(tx);
            if (send(fd, tx, n, 0) != (ssize_t)n) { ESP_LOGW(TAG, "send failed"); return reached; }
        }

        fd_set r;
        FD_ZERO(&r);
        FD_SET(fd, &r);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 20 * 1000 };
        if (select(fd + 1, &r, NULL, NULL, &tv) > 0) {
            int n = recv(fd, buf, sizeof buf, 0);
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                ESP_LOGW(TAG, "the adapter closed the connection");
                return reached;
            }
            if (n > 0) {
                xSemaphoreTake(s_mux, portMAX_DELAY);
                elm_link_rx(&s_link, &s_car, buf, (size_t)n, link_ms());
                xSemaphoreGive(s_mux);
            }
        }
        if (xEventGroupGetBits(s_events) & BIT_DISCONNECT) { ESP_LOGW(TAG, "WiFi dropped"); return reached; }

        uint32_t now = link_ms();
        if (reached && now - last_stats >= 30000u) {
            /* Measure real ECU throughput (not adapter voltage or AT commands). */
            double rate = (s_link.good - previous_good) * 1000.0 / (now - last_stats);
            previous_good = s_link.good;
            last_stats = now;
            ESP_LOGI(TAG, "ECU %.1f replies/s (%s), answered %u, unanswered %u; rpm %.0f, coolant %.0f C, %.1f V",
                     rate, s_link.plain_pid ? "plain" : "one-line",
                     (unsigned)s_link.good, (unsigned)s_link.bad, (double)s_car.rpm, (double)s_car.coolant_c, (double)s_car.batt_v);
        }
    }
}

static void link_task(void *arg)
{
    (void)arg;
    if (wifi_up() != ESP_OK) {
        ESP_LOGE(TAG, "WiFi would not start; no car link");
        s_presence = CAR_LINK_ABSENT;
        vTaskDelete(NULL);
        return;
    }

    if (DASH_MODE == DASH_MODE_AUTO) {
        while (!adapter_in_range()) {
            if (s_presence != CAR_LINK_ABSENT) ESP_LOGI(TAG, "no WiFi network \"%s\" in range: demo mode", ELM_WIFI_SSID);
            s_presence = CAR_LINK_ABSENT;
            vTaskDelay(pdMS_TO_TICKS(DEMO_RESCAN_MS));
        }
        ESP_LOGI(TAG, "WiFi network \"%s\" found: car mode", ELM_WIFI_SSID);
    }
    s_presence = CAR_LINK_PRESENT;

    for (unsigned attempt = 0;;) {
        bool reached = false;
        if (wifi_join()) {
            int fd = tcp_open();
            if (fd >= 0) {
                ESP_LOGI(TAG, "connected to the adapter at %s:%d", ELM_IP, ELM_PORT);
                reached = session(fd);
                close(fd);
            } else {
                ESP_LOGW(TAG, "no TCP connection to %s:%d", ELM_IP, ELM_PORT);
            }
        }
        if (reached) attempt = 0;       /* it worked for a while: start the back-off again */
        attempt++;
        xSemaphoreTake(s_mux, portMAX_DELAY);
        s_car.link_stage = CAR_LINK_DOWN;
        s_car.reconnect_try = (uint8_t)(attempt > 255 ? 255 : attempt);
        xSemaphoreGive(s_mux);
        ESP_LOGI(TAG, "reconnect try %u in %u ms", attempt, (unsigned)elm_backoff_ms(attempt));
        vTaskDelay(pdMS_TO_TICKS(elm_backoff_ms(attempt)));
    }
}

esp_err_t car_link_start(void)
{
    s_mux = xSemaphoreCreateMutex();
    s_events = xEventGroupCreate();
    if (!s_mux || !s_events) return ESP_ERR_NO_MEM;
    s_presence = CAR_LINK_SEARCHING;
    if (xTaskCreatePinnedToCore(link_task, "car_link", 6144, NULL, 5, NULL, 0) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}
