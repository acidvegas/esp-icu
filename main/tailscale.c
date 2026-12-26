// ESP-ICU - Developed by acidvegas in C (https://github.com/acidvegas)
// tailscale.c
//
// Optional Tailscale connection through MicroLink. The auth key comes from TS_KEY in config.h, or from
// the web UI. One task owns the client: it starts once Wi-Fi has an address, moves to the new network when Wi-Fi
// changes, and restarts with a new key. The key is only needed to join: it is erased once connected, and
// the node keys MicroLink keeps in flash identify the camera from then on.

#include <stdio.h>
#include <string.h>
#include "config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "microlink.h"
#include "espicu.h"
#include "nvs.h"

#define N_IP  BIT0 // Wi-Fi got an address
#define N_KEY BIT1 // the saved key changed
#define N_UP  BIT2 // connected

static const char *TAG = "tailscale";

static TaskHandle_t      task;
static SemaphoreHandle_t lock; // guards ml
static microlink_t      *ml;
static char              key[TS_KEY_MAX]; // MicroLink keeps a pointer to it, so only the task writes it
static volatile bool     enabled;

// The config.h key is used until the camera has joined, or a key was set in the web UI.
static void key_load(void) {
    nvs_handle_t h;
    size_t       len = sizeof(key);
    uint8_t      on  = TS_KEY[0] != 0;
    strlcpy(key, TS_KEY, sizeof(key));
    if (nvs_open("espicu", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_str(h, "tskey", key, &len); // leaves key alone when nothing is saved
        nvs_get_u8(h, "tson", &on);
        nvs_close(h);
    }
    enabled = on;
}

static void key_save(const char *k, bool on) {
    nvs_handle_t h;
    if (nvs_open("espicu", NVS_READWRITE, &h) != ESP_OK)
        return;
    nvs_set_str(h, "tskey", k);
    nvs_set_u8(h, "tson", on);
    nvs_commit(h);
    nvs_close(h);
}

// Saves the auth key and reconnects with it. An empty key turns Tailscale off.
void tailscale_set_key(const char *k) {
    key_save(k, k[0]);
    enabled = k[0];
    xTaskNotify(task, N_KEY, eSetBits);
}

static void client_set(microlink_t *m) {
    xSemaphoreTake(lock, portMAX_DELAY);
    ml = m;
    xSemaphoreGive(lock);
}

static void on_state(microlink_t *m, microlink_state_t state, void *arg) {
    if (state == ML_STATE_CONNECTED)
        xTaskNotify(task, N_UP, eSetBits);
}

static void client_start(void) {
    microlink_config_t c = {.auth_key = key, .device_name = HOSTNAME};
    microlink_t       *m = microlink_init(&c);
    if (m)
        microlink_set_state_callback(m, on_state, NULL);
    if (!m || microlink_start(m) != ESP_OK) {
        ESP_LOGE(TAG, "could not start");
        microlink_destroy(m);
        return;
    }
    client_set(m);
}

static void tailscale_task(void *arg) {
    bool online = false;
    for (;;) {
        uint32_t n = 0;
        xTaskNotifyWait(0, UINT32_MAX, &n, ml ? portMAX_DELAY : pdMS_TO_TICKS(30000)); // retry a failed start
        if (n & N_IP)
            online = true;
        if (n & N_KEY) {
            microlink_t *old = ml;
            client_set(NULL);
            microlink_destroy(old);
            key_load();
        } else if ((n & N_UP) && key[0]) {
            key[0] = 0;
            key_save("", true);
        }
        if (ml && (n & N_IP))
            microlink_rebind(ml);
        else if (!ml && online && enabled)
            client_start();
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data) {
    xTaskNotify(task, N_IP, eSetBits);
}

// {"on":..,"state":..,"ip":..}. Needs 128 bytes.
void tailscale_json(char *s) {
    static const char *const names[] = {
        [ML_STATE_IDLE] = "starting", [ML_STATE_WIFI_WAIT] = "waiting for Wi-Fi", [ML_STATE_CONNECTING] = "connecting",
        [ML_STATE_REGISTERING] = "registering", [ML_STATE_CONNECTED] = "connected", [ML_STATE_RECONNECTING] = "reconnecting",
        [ML_STATE_ERROR] = "error", [ML_STATE_AUTH_FAILED] = "auth key rejected", [ML_STATE_NEEDS_LOGIN] = "needs login",
    };
    char        ip[16] = "";
    const char *state  = enabled ? "not running" : "off";
    xSemaphoreTake(lock, portMAX_DELAY);
    if (ml) {
        state = names[microlink_get_state(ml)];
        if (microlink_get_vpn_ip(ml))
            microlink_ip_to_str(microlink_get_vpn_ip(ml), ip);
    }
    xSemaphoreGive(lock);
    sprintf(s, "{\"on\":%s,\"state\":\"%s\",\"ip\":\"%s\"}", enabled ? "true" : "false", state, ip);
}

// Call right after wifi_start(), which creates the event loop and takes seconds to get an address.
void tailscale_start(void) {
    lock = xSemaphoreCreateMutex();
    key_load();
    xTaskCreate(tailscale_task, "tailscale", 6144, NULL, 4, &task); // writes NVS, so the stack stays internal
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_ip, NULL);
}
