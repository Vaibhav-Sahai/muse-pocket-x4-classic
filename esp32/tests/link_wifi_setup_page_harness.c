// Runs the parts of the Wi-Fi setup page that need no network.
#include "wifi_setup_page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do {                                          \
        if (!(cond)) {                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #cond);    \
            exit(1);                                              \
        }                                                         \
    } while (0)

static void test_form(void) {
    char out[33];
    const char *body = "ssid=Ana%E2%80%99s+iPhone&password=a%26b%3Dc%2B1";
    CHECK(wifi_page_field(body, "ssid", out, sizeof(out)));
    CHECK(strcmp(out, "Ana\xe2\x80\x99s iPhone") == 0);
    CHECK(wifi_page_field(body, "password", out, sizeof(out)));
    CHECK(strcmp(out, "a&b=c+1") == 0);
    CHECK(!wifi_page_field(body, "pass", out, sizeof(out)));
    CHECK(!wifi_page_field("xssid=A", "ssid", out, sizeof(out)));
    CHECK(wifi_page_field("ssid=&password=x", "ssid", out, sizeof(out)) && !out[0]);
    CHECK(!wifi_page_field("", "ssid", out, sizeof(out)));

    // Cut short, not hex, or hiding a zero byte.
    CHECK(!wifi_page_field("ssid=A%4", "ssid", out, sizeof(out)) && !out[0]);
    CHECK(!wifi_page_field("ssid=A%", "ssid", out, sizeof(out)));
    CHECK(!wifi_page_field("ssid=A%zz", "ssid", out, sizeof(out)));
    CHECK(!wifi_page_field("ssid=Home%00x", "ssid", out, sizeof(out)));

    // 32 characters fit in 33 bytes, 33 don't.
    CHECK(wifi_page_field("ssid=12345678901234567890123456789012", "ssid", out, sizeof(out)));
    CHECK(!wifi_page_field("ssid=123456789012345678901234567890123", "ssid", out, sizeof(out)));
}

static void test_problems(void) {
    char pass[66];
    CHECK(!wifi_page_problem("Home", ""));
    CHECK(!wifi_page_problem("Home", "12345678"));
    CHECK(wifi_page_problem("", "12345678"));
    CHECK(wifi_page_problem("Home", "1234567"));
    memset(pass, 'a', 65);
    pass[65] = '\0';
    CHECK(wifi_page_problem("Home", pass));
    pass[64] = '\0';
    CHECK(!wifi_page_problem("Home", pass)); // a 64-digit key
    pass[10] = 'z';
    CHECK(wifi_page_problem("Home", pass));
    pass[63] = '\0';
    CHECK(!wifi_page_problem("Home", pass));
}

static void test_escape(void) {
    char out[64];
    CHECK(wifi_page_escape("<b>\"A\" & 'B'", out, sizeof(out)));
    CHECK(strcmp(out, "&lt;b&gt;&quot;A&quot; &amp; &#39;B&#39;") == 0);
    CHECK(wifi_page_escape("abc", out, 4));
    CHECK(!wifi_page_escape("abcd", out, 4) && !out[0]);
    CHECK(!wifi_page_escape("\"", out, 6));
}

static void test_names(void) {
    CHECK(wifi_page_same_name("Home", "Home"));
    CHECK(wifi_page_same_name("Ana's iPhone", "Ana\xe2\x80\x99s iPhone"));
    CHECK(wifi_page_same_name("Ana\xe2\x80\x98s iPhone", "Ana's iPhone"));
    CHECK(wifi_page_same_name("Home ", "Home"));
    CHECK(!wifi_page_same_name("Home", "Home 5G"));
    CHECK(!wifi_page_same_name("Home 5G", "Home"));
    CHECK(!wifi_page_same_name("home", "Home"));
    CHECK(!wifi_page_same_name("Ana", "Ana\xe2\x80"));
}

static void test_dns(void) {
    const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t query[] = {0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                       1, 'a', 2, 'i', 'o', 0, 0, 1, 0, 1};
    uint8_t out[128];
    size_t n = wifi_page_dns_answer(query, sizeof(query), ip, out, sizeof(out));
    CHECK(n == sizeof(query) + 16);
    CHECK(out[0] == 0x12 && out[1] == 0x34 && (out[2] & 0x80) && out[7] == 1);
    CHECK(memcmp(out + n - 4, ip, 4) == 0);

    query[sizeof(query) - 3] = 28; // IPv6: no address, and no error
    n = wifi_page_dns_answer(query, sizeof(query), ip, out, sizeof(out));
    CHECK(n == sizeof(query) && out[7] == 0 && (out[3] & 0x0f) == 0);

    // Every cut-short query, copied to memory of exactly its size so a sanitizer sees any
    // read past the end.
    for (size_t len = 0; len < sizeof(query); len++) {
        uint8_t *cut = malloc(len ? len : 1);
        memcpy(cut, query, len);
        CHECK(wifi_page_dns_answer(cut, len, ip, out, sizeof(out)) == 0);
        free(cut);
    }
    CHECK(wifi_page_dns_answer(query, sizeof(query), ip, out, sizeof(query)) == 0);
    query[12] = 0xc0;
    CHECK(wifi_page_dns_answer(query, sizeof(query), ip, out, sizeof(out)) == 0);
    query[12] = 1;
    query[2] = 0x81; // an answer, not a question
    CHECK(wifi_page_dns_answer(query, sizeof(query), ip, out, sizeof(out)) == 0);
}

int main(void) {
    test_form();
    test_problems();
    test_escape();
    test_names();
    test_dns();
    puts("wifi_setup_page: ok");
    return 0;
}
