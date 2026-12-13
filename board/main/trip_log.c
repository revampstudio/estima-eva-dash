/* trip_log.c - the trip log on the board: firmware/logic/triplog.c writing into the "triplog"
 * flash partition (board/partitions.csv), from a low-priority task of its own.
 *
 * The LVGL tick hands over one snapshot a second through a short queue and never waits: if the
 * queue is full that second is skipped (the log notes the gap). The task writes what it has every
 * 5 s, so a power cut loses at most the last few seconds. Any flash error stops the log and
 * nothing else: the dashboard, the sounds and the car link carry on as if it were not there.
 * With the app running from PSRAM (CONFIG_SPIRAM_XIP_FROM_PSRAM) the cache stays on while the
 * flash is written or erased, so the screen keeps drawing.
 */
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "platform.h"
#include "triplog.h"

#define FLUSH_MS 5000u

static const char *TAG = "triplog";
static const esp_partition_t *s_part;
static QueueHandle_t s_q;
static volatile bool s_stopped;

static int p_read(void *u, uint32_t off, void *buf, uint32_t len)
{ (void)u; return esp_partition_read(s_part, off, buf, len) == ESP_OK ? 0 : -1; }
static int p_write(void *u, uint32_t off, const void *buf, uint32_t len)
{ (void)u; return esp_partition_write(s_part, off, buf, len) == ESP_OK ? 0 : -1; }
static int p_erase(void *u, uint32_t off)
{ (void)u; return esp_partition_erase_range(s_part, off, TLOG_SECTOR) == ESP_OK ? 0 : -1; }

static void stop(const char *why)
{
    s_stopped = true;
    ESP_LOGW(TAG, "trip log stopped: %s (the dashboard carries on)", why);
}

static void task(void *arg)
{
    (void)arg;
    static tlog_t log;
    static tlog_flash_t flash;
    static tlog_snap_t snap;
    flash.sectors = s_part->size / TLOG_SECTOR;
    flash.read = p_read; flash.write = p_write; flash.erase = p_erase;
    /* a session starts with the first second from the car (main.c sends nothing before the ECU
     * has answered), so power-ups on the bench do not use up the ring */
    while (xQueueReceive(s_q, &snap, portMAX_DELAY) != pdTRUE) {}
    if (!tlog_open(&log, &flash)) { stop("could not open the partition"); vTaskDelete(NULL); return; }
    tlog_record(&log, &snap);
    ESP_LOGI(TAG, "session %u, sector %u of %u", (unsigned)log.session, (unsigned)log.sector, (unsigned)flash.sectors);
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        if (xQueueReceive(s_q, &snap, pdMS_TO_TICKS(1000)) == pdTRUE) tlog_record(&log, &snap);
        if (xTaskGetTickCount() - last >= pdMS_TO_TICKS(FLUSH_MS)) {
            last = xTaskGetTickCount();
            tlog_flush(&log);
        }
        if (!log.ok) { stop("flash write or erase failed"); vTaskDelete(NULL); return; }
    }
}

void trip_log_start(void)
{
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "triplog");
    if (!s_part) { stop("no \"triplog\" partition (flash the full image at 0x0)"); return; }
    s_q = xQueueCreate(4, sizeof(tlog_snap_t));
    if (!s_q || xTaskCreatePinnedToCore(task, "triplog", 4096, NULL, 1, NULL, 0) != pdPASS) { stop("no memory for its task"); return; }
}

void trip_log_second(const tlog_snap_t *snap)
{
    if (s_q && !s_stopped) xQueueSend(s_q, snap, 0);       /* never waits */
}
