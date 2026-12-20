#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_system.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "tcpip_adapter.h"

#include "driver/gpio.h"
#include "driver/uart.h"

#include "esp_http_server.h"

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");
extern const char style_css_start[] asm("_binary_style_css_start");
extern const char style_css_end[] asm("_binary_style_css_end");
extern const char app_js_start[] asm("_binary_app_js_start");
extern const char app_js_end[] asm("_binary_app_js_end");

static const char *TAG = "rf_switch";

#define UART_PORT UART_NUM_0
#define UART_BUF_SIZE 256

/* NodeMCU ESP-12F mapping: D1..D8 */
static const gpio_num_t relay_gpios[8] = {
    GPIO_NUM_5,   /* D1 */
    GPIO_NUM_4,   /* D2 */
    GPIO_NUM_0,   /* D3 */
    GPIO_NUM_2,   /* D4 */
    GPIO_NUM_14,  /* D5 */
    GPIO_NUM_12,  /* D6 */
    GPIO_NUM_13,  /* D7 */
    GPIO_NUM_15   /* D8 */
};

static const char *relay_names[8] = {
    "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8"
};

static int relay_state[8] = {0};

static void apply_relay(int idx, int on)
{
    if (idx < 0 || idx >= 8) return;
    relay_state[idx] = on ? 1 : 0;
    gpio_set_level(relay_gpios[idx], relay_state[idx]);
    ESP_LOGI(TAG, "%s -> %s", relay_names[idx], relay_state[idx] ? "HIGH" : "LOW");
}

static void toggle_relay(int idx)
{
    if (idx < 0 || idx >= 8) return;
    apply_relay(idx, !relay_state[idx]);
}

static void gpio_init_relays(void)
{
    uint32_t pin_mask = 0;
    for (int i = 0; i < 8; i++) {
        pin_mask |= (1ULL << relay_gpios[i]);
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);

    for (int i = 0; i < 8; i++) {
        apply_relay(i, 0);
    }
}

static void uart_init_console(void)
{
    uart_config_t uart_config = {
        .baud_rate = CONFIG_ESP_CONSOLE_UART_BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE
    };
    uart_param_config(UART_PORT, &uart_config);
    uart_driver_install(UART_PORT, UART_BUF_SIZE * 2, 0, 0, NULL, 0);
    ESP_LOGI(TAG, "UART ready. Send 1-8 to toggle D1-D8, 0 to turn all off.");
}

static void uart_task(void *arg)
{
    uint8_t data[UART_BUF_SIZE];
    while (1) {
        int len = uart_read_bytes(UART_PORT, data, sizeof(data) - 1, pdMS_TO_TICKS(100));
        if (len > 0) {
            for (int i = 0; i < len; i++) {
                char c = (char)data[i];
                if (c >= '1' && c <= '8') {
                    int idx = c - '1';
                    toggle_relay(idx);
                    printf("OK %s=%d\r\n", relay_names[idx], relay_state[idx]);
                } else if (c == '0') {
                    for (int j = 0; j < 8; j++) apply_relay(j, 0);
                    printf("OK ALL=0\r\n");
                } else if (c == '?') {
                    for (int j = 0; j < 8; j++) {
                        printf("%s=%d ", relay_names[j], relay_state[j]);
                    }
                    printf("\r\n");
                } else if (c == '\r' || c == '\n' || c == ' ') {
                    /* ignore */
                } else {
                    printf("ERR use 1-8 toggle, 0 off, ? status\r\n");
                }
            }
        }
    }
}

static esp_err_t send_json_state(httpd_req_t *req)
{
    char buf[160];
    int n = snprintf(buf, sizeof(buf),
        "{\"ok\":true,\"pins\":[%d,%d,%d,%d,%d,%d,%d,%d]}",
        relay_state[0], relay_state[1], relay_state[2], relay_state[3],
        relay_state[4], relay_state[5], relay_state[6], relay_state[7]);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, buf, n);
    return ESP_OK;
}

static esp_err_t send_json_error(httpd_req_t *req, const char *msg)
{
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "{\"ok\":false,\"error\":\"%s\"}", msg);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_send(req, buf, n);
    return ESP_OK;
}

static int query_get_int(httpd_req_t *req, const char *key, int def)
{
    char q[128];
    char val[16];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) return def;
    if (httpd_query_key_value(q, key, val, sizeof(val)) != ESP_OK) return def;
    return atoi(val);
}

static esp_err_t send_embedded(httpd_req_t *req, const char *start, const char *end, const char *type)
{
    httpd_resp_set_type(req, type);
    httpd_resp_send(req, start, end - start - 1);
    return ESP_OK;
}

static esp_err_t index_get_handler(httpd_req_t *req)
{
    return send_embedded(req, index_html_start, index_html_end, "text/html");
}

static esp_err_t style_get_handler(httpd_req_t *req)
{
    return send_embedded(req, style_css_start, style_css_end, "text/css");
}

static esp_err_t app_js_get_handler(httpd_req_t *req)
{
    return send_embedded(req, app_js_start, app_js_end, "application/javascript");
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    return send_json_state(req);
}

static esp_err_t pin_get_handler(httpd_req_t *req)
{
    int d = query_get_int(req, "d", -1);
    int v = query_get_int(req, "v", -1);
    if (d < 1 || d > 8) return send_json_error(req, "d must be 1-8");
    if (v != 0 && v != 1) return send_json_error(req, "v must be 0 or 1");
    apply_relay(d - 1, v);
    return send_json_state(req);
}

static esp_err_t toggle_get_handler(httpd_req_t *req)
{
    int d = query_get_int(req, "d", -1);
    if (d < 1 || d > 8) return send_json_error(req, "d must be 1-8");
    toggle_relay(d - 1);
    return send_json_state(req);
}

static esp_err_t alloff_post_handler(httpd_req_t *req)
{
    for (int i = 0; i < 8; i++) apply_relay(i, 0);
    return send_json_state(req);
}

static httpd_handle_t start_webserver(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 8;

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return NULL;
    }

    httpd_uri_t index_uri = { .uri = "/", .method = HTTP_GET, .handler = index_get_handler, .user_ctx = NULL };
    httpd_uri_t style_uri = { .uri = "/style.css", .method = HTTP_GET, .handler = style_get_handler, .user_ctx = NULL };
    httpd_uri_t app_js_uri = { .uri = "/app.js", .method = HTTP_GET, .handler = app_js_get_handler, .user_ctx = NULL };
    httpd_uri_t status_uri = { .uri = "/api/status", .method = HTTP_GET, .handler = status_get_handler, .user_ctx = NULL };
    httpd_uri_t pin_uri = { .uri = "/api/pin", .method = HTTP_GET, .handler = pin_get_handler, .user_ctx = NULL };
    httpd_uri_t toggle_uri = { .uri = "/api/toggle", .method = HTTP_GET, .handler = toggle_get_handler, .user_ctx = NULL };
    httpd_uri_t alloff_uri = { .uri = "/api/alloff", .method = HTTP_POST, .handler = alloff_post_handler, .user_ctx = NULL };

    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &style_uri);
    httpd_register_uri_handler(server, &app_js_uri);
    httpd_register_uri_handler(server, &status_uri);
    httpd_register_uri_handler(server, &pin_uri);
    httpd_register_uri_handler(server, &toggle_uri);
    httpd_register_uri_handler(server, &alloff_uri);

    ESP_LOGI(TAG, "HTTP server started");
    return server;
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected, retrying...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IP: %s", ip4addr_ntoa(&event->ip_info.ip));
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *e = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "Station joined, AID=%d", e->aid);
    }
}

static void wifi_init(void)
{
    tcpip_adapter_init();
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));

#ifdef CONFIG_WIFI_AP_MODE
    wifi_config_t wifi_config = { 0 };
    strncpy((char *)wifi_config.ap.ssid, CONFIG_WIFI_SSID, sizeof(wifi_config.ap.ssid) - 1);
    strncpy((char *)wifi_config.ap.password, CONFIG_WIFI_PASSWORD, sizeof(wifi_config.ap.password) - 1);
    wifi_config.ap.ssid_len = strlen(CONFIG_WIFI_SSID);
    wifi_config.ap.max_connection = 4;
    wifi_config.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;
    if (strlen(CONFIG_WIFI_PASSWORD) == 0) {
        wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_AP, &wifi_config));
    ESP_LOGI(TAG, "WiFi AP started. SSID:%s password:%s", CONFIG_WIFI_SSID, CONFIG_WIFI_PASSWORD);
    ESP_LOGI(TAG, "Connect and open http://192.168.4.1/");
#else
    wifi_config_t wifi_config = { 0 };
    strncpy((char *)wifi_config.sta.ssid, CONFIG_WIFI_SSID, sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, CONFIG_WIFI_PASSWORD, sizeof(wifi_config.sta.password) - 1);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(ESP_IF_WIFI_STA, &wifi_config));
    ESP_LOGI(TAG, "WiFi STA connecting to SSID:%s", CONFIG_WIFI_SSID);
#endif

    ESP_ERROR_CHECK(esp_wifi_start());
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    gpio_init_relays();
    uart_init_console();
    wifi_init();
    start_webserver();

    xTaskCreate(uart_task, "uart_task", 2048, NULL, 10, NULL);

    ESP_LOGI(TAG, "RF switch ready");
}
