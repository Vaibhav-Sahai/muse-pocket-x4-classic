#include "wifi_setup.h"

#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "wifi_setup_page.h"

static const char *TAG = "link.wifi_setup";

#define FORM_MAX 512          // a name and a password with every byte escaped take 310
#define NAMES_SHOWN 8
#define LAST_PAGE_MS 2000     // for the phone to receive "Saved" before the Wi-Fi goes

// Used by the page's handlers, which all run on the one server task, and by wifi_setup_run()
// before the server starts and after it stops.
static const wifi_scan_entry_t *s_nearby;
static int s_nearby_count;
static char s_ssid[33];
static char s_password[65];
static atomic_bool s_entered;

static const char PAGE_START[] =
    "<!doctype html><html lang=en><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Muse Pocket</title><style>"
    "body{font:17px/1.4 system-ui,sans-serif;max-width:26em;margin:2em auto;padding:0 1em}"
    "label{display:block;margin:1em 0 .3em}"
    "input{font:inherit;width:100%;box-sizing:border-box;padding:.6em}"
    "button{font:inherit;padding:.5em .8em;margin:.3em .3em 0 0}"
    ".save{width:100%;margin-top:1.4em;background:#000;color:#fff;border:0;padding:.8em}"
    ".bad{border:2px solid;padding:.6em}</style>";

static const char PAGE_HELP[] =
    "<p>For a phone's hotspot, type its name exactly as the phone shows it. On an iPhone that "
    "is Settings &gt; General &gt; About &gt; Name, and Maximize Compatibility must be on in "
    "Settings &gt; Personal Hotspot.</p>"
    "<p>5 GHz-only networks and ones with a sign-in page don't work.</p></html>";

static const char PAGE_SAVED[] =
    "<h1>Saved</h1><p>The reader now closes this Wi-Fi and joins the network.</p>"
    "<p>If it is this phone's hotspot, turn it on now and stay on its settings screen until the "
    "reader has joined.</p></html>";

static esp_err_t send_form(httpd_req_t *req, const char *problem) {
    char escaped[6 * 32 + 1];
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, PAGE_START), TAG, "page");
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, "<h1>Add a network</h1>"), TAG, "page");
    if (problem) {
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, "<p class=bad>"), TAG, "page");
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, problem), TAG, "page");
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, "</p>"), TAG, "page");
    }
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(
        req, "<form method=post action=/save><label for=n>Network name</label>"
             "<input id=n name=ssid maxlength=32 required autocomplete=off autocapitalize=none "
             "autocorrect=off spellcheck=false value=\""), TAG, "page");
    if (wifi_page_escape(s_ssid, escaped, sizeof(escaped)) && escaped[0]) {
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, escaped), TAG, "page");
    }
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, "\">"), TAG, "page");
    for (int i = 0; i < s_nearby_count && i < NAMES_SHOWN; i++) {
        if (!wifi_page_escape(s_nearby[i].ssid, escaped, sizeof(escaped)) || !escaped[0]) continue;
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(
            req, "<button type=button onclick=\"n.value=this.textContent\">"), TAG, "page");
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, escaped), TAG, "page");
        ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, "</button>"), TAG, "page");
    }
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(
        req, "<label for=p>Password</label><input id=p name=password maxlength=64 "
             "autocomplete=off autocapitalize=none autocorrect=off spellcheck=false "
             "placeholder='empty if it has none'><button class=save>Save</button></form>"),
        TAG, "page");
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, PAGE_HELP), TAG, "page");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t send_saved(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, PAGE_START), TAG, "page");
    ESP_RETURN_ON_ERROR(httpd_resp_sendstr_chunk(req, PAGE_SAVED), TAG, "page");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t on_page(httpd_req_t *req) {
    return atomic_load(&s_entered) ? send_saved(req) : send_form(req, NULL);
}

// Every other address leads to the page, so that a phone checking for internet shows it.
static esp_err_t on_other(httpd_req_t *req) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://" POCKET_WIFI_SETUP_ADDRESS "/");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "Muse Pocket");
}

static esp_err_t on_save(httpd_req_t *req) {
    static char body[FORM_MAX]; // it holds a password, so it is cleared below
    if (atomic_load(&s_entered)) return send_saved(req); // sent twice: the first one counts
    if (req->content_len >= sizeof(body)) return send_form(req, "That is too long.");
    size_t have = 0;
    int waits = 0;
    while (have < req->content_len) {
        int got = httpd_req_recv(req, body + have, req->content_len - have);
        if (got == HTTPD_SOCK_ERR_TIMEOUT && ++waits < 3) continue;
        if (got <= 0) {
            memset(body, 0, sizeof(body));
            return ESP_FAIL;
        }
        have += (size_t)got;
    }
    body[have] = '\0';
    bool named = wifi_page_field(body, "ssid", s_ssid, sizeof(s_ssid));
    bool keyed = wifi_page_field(body, "password", s_password, sizeof(s_password));
    memset(body, 0, sizeof(body));
    const char *problem = !named   ? "Check the name: it is empty or too long."
                          : !keyed ? "Check the password: it is too long."
                                   : wifi_page_problem(s_ssid, s_password);
    if (problem) {
        memset(s_password, 0, sizeof(s_password));
        return send_form(req, problem);
    }
    esp_err_t err = send_saved(req);
    atomic_store(&s_entered, true); // even if the phone has gone: the details are complete
    return err;
}

static httpd_handle_t start_page(void) {
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 5120;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&server, &config) != ESP_OK) return NULL;
    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = on_page},
        {.uri = "/save", .method = HTTP_POST, .handler = on_save},
        {.uri = "/*", .method = HTTP_GET, .handler = on_other},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        if (httpd_register_uri_handler(server, &uris[i]) != ESP_OK) {
            httpd_stop(server);
            return NULL;
        }
    }
    return server;
}

// Answers name lookups. Without it the page still opens by its address, so a failure is
// only logged.
static int open_dns(void) {
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) return -1;
    struct sockaddr_in here = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    struct timeval wait = {.tv_usec = 200 * 1000};
    if (bind(sock, (struct sockaddr *)&here, sizeof(here)) != 0
        || setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait)) != 0) {
        close(sock);
        return -1;
    }
    return sock;
}

// Answers at most one lookup, and returns after 200 ms without one.
static void serve_dns(int sock) {
    static uint8_t query[300], answer[320];
    if (sock < 0) {
        vTaskDelay(pdMS_TO_TICKS(200));
        return;
    }
    struct sockaddr_in from;
    socklen_t from_len = sizeof(from);
    int len = recvfrom(sock, query, sizeof(query), 0, (struct sockaddr *)&from, &from_len);
    if (len <= 0) {
        vTaskDelay(1); // a socket error returns at once
        return;
    }
    uint8_t address[4];
    uint32_t ip = inet_addr(POCKET_WIFI_SETUP_ADDRESS);
    memcpy(address, &ip, sizeof(address));
    size_t n = wifi_page_dns_answer(query, (size_t)len, address, answer, sizeof(answer));
    if (n) sendto(sock, answer, n, 0, (struct sockaddr *)&from, from_len);
}

// Letters and digits that can't be mistaken for each other.
static void make_password(char out[WIFI_SETUP_PASSWORD_SIZE]) {
    static const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789";
    const uint8_t count = sizeof(letters) - 1;
    for (int i = 0; i < WIFI_SETUP_PASSWORD_SIZE - 1;) {
        uint8_t byte = (uint8_t)esp_random();
        if (byte >= 256 / count * count) continue; // or the first letters come up more often
        out[i++] = letters[byte % count];
    }
    out[WIFI_SETUP_PASSWORD_SIZE - 1] = '\0';
}

static bool open_wifi(const char *password) {
    static esp_netif_t *netif; // kept: the event handlers it registers stay
    if (!netif) netif = esp_netif_create_default_wifi_ap(); // it is 192.168.4.1
    if (!netif) return false;
    wifi_config_t config = {
        .ap = {
            .ssid = POCKET_WIFI_SETUP_NAME,
            .ssid_len = sizeof(POCKET_WIFI_SETUP_NAME) - 1,
            .channel = 1,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .max_connection = 2,
        },
    };
    memcpy(config.ap.password, password, WIFI_SETUP_PASSWORD_SIZE);
    // Beside the station rather than instead of it, so wifi_mgr finds its side as it left it.
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &config);
    memset(&config, 0, sizeof(config));
    if (err != ESP_OK) ESP_LOGE(TAG, "opening the setup wifi failed: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

wifi_setup_result_t wifi_setup_run(const wifi_scan_entry_t *nearby, int nearby_count,
                                   int timeout_ms, const atomic_bool *stop,
                                   void (*opened)(const char *password), char *ssid,
                                   char *password) {
    wifi_setup_result_t result = WIFI_SETUP_FAILED;
    char key[WIFI_SETUP_PASSWORD_SIZE];
    httpd_handle_t server = NULL;
    int dns = -1;
    ssid[0] = password[0] = '\0';
    memset(s_ssid, 0, sizeof(s_ssid));
    memset(s_password, 0, sizeof(s_password));
    atomic_store(&s_entered, false);
    s_nearby = nearby;
    s_nearby_count = nearby_count;

    make_password(key);
    if (!open_wifi(key)) goto done;
    server = start_page();
    if (!server) {
        ESP_LOGE(TAG, "starting the setup page failed");
        goto done;
    }
    dns = open_dns();
    if (dns < 0) ESP_LOGW(TAG, "no name lookups; the page opens by its address only");
    ESP_LOGI(TAG, "setup wifi open");
    opened(key);

    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    result = WIFI_SETUP_TIMED_OUT;
    while (esp_timer_get_time() < deadline) {
        if (atomic_load(stop)) {
            result = WIFI_SETUP_STOPPED;
            break;
        }
        if (atomic_load(&s_entered)) {
            result = WIFI_SETUP_ENTERED;
            int64_t last = esp_timer_get_time() + LAST_PAGE_MS * 1000;
            while (esp_timer_get_time() < last) serve_dns(dns);
            break;
        }
        serve_dns(dns);
    }

done:
    if (server) httpd_stop(server); // waits for a page being sent
    if (dns >= 0) close(dns);
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) ESP_LOGE(TAG, "closing the setup wifi failed: %s", esp_err_to_name(err));
    ESP_LOGI(TAG, "setup wifi closed");
    if (result == WIFI_SETUP_ENTERED) {
        strcpy(ssid, s_ssid);
        strcpy(password, s_password);
    }
    memset(s_ssid, 0, sizeof(s_ssid));
    memset(s_password, 0, sizeof(s_password));
    memset(key, 0, sizeof(key));
    s_nearby = NULL;
    s_nearby_count = 0;
    return result;
}
