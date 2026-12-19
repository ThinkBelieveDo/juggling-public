// pio test -e native -f test_serial_setup
#include <unity.h>
#include <stdio.h>
#include <string.h>
#include "serial_setup.h"
#include "setup_ap.h"

static const char* BOARD_HOST = "api.getjuggling.com";

void setUp() {}
void tearDown() {}

static const char* parse(const char* json, bool hasKey = true, bool hasWifi = false) {
    static SetupRequest r;
    return jgl_parse_setup(json, hasKey, hasWifi, BOARD_HOST, &r);
}

static void test_good_request_is_read_whole() {
    SetupRequest r;
    const char* err = jgl_parse_setup(
        R"({"ssid":"Home","pass":"a\"b\\c d long","key":"jgl_abcdefghijklmnop","zone":"Pacific/Auckland"})", true, false, BOARD_HOST, &r);
    TEST_ASSERT_NULL(err);
    TEST_ASSERT_EQUAL_STRING("Home", r.ssid);
    TEST_ASSERT_EQUAL_STRING("a\"b\\c d long", r.pass);
    TEST_ASSERT_EQUAL_STRING("jgl_abcdefghijklmnop", r.key);
    TEST_ASSERT_EQUAL_STRING("Pacific/Auckland", r.zone);
}

static void test_open_network_and_kept_key() {
    TEST_ASSERT_NULL(parse(R"({"ssid":"Cafe","pass":"","key":"","zone":"Europe/London"})"));
}

static void test_each_bad_field_is_named() {
    TEST_ASSERT_EQUAL_STRING("bad_json", parse("{not json"));
    TEST_ASSERT_EQUAL_STRING("bad_json", parse("[1,2]"));
    TEST_ASSERT_EQUAL_STRING("ssid", parse(R"({"ssid":"","pass":"","key":"","zone":"UTC"})"));
    TEST_ASSERT_EQUAL_STRING("ssid", parse(R"({"ssid":"123456789012345678901234567890123","pass":"","key":"","zone":"UTC"})"));
    TEST_ASSERT_EQUAL_STRING("pass", parse(R"({"ssid":"Home","pass":"short","key":"","zone":"UTC"})"));
    TEST_ASSERT_EQUAL_STRING("pass", parse(R"({"ssid":"Home","pass":"1234567890123456789012345678901234567890123456789012345678901234","key":"","zone":"UTC"})"));
    TEST_ASSERT_EQUAL_STRING("key", parse(R"({"ssid":"Home","pass":"","key":"12345678901234567890123456789012345678901234567890123456789012345","zone":"UTC"})"));
    TEST_ASSERT_EQUAL_STRING("zone", parse(R"({"ssid":"Home","pass":"","key":"","zone":"Mars/Olympus"})"));
    TEST_ASSERT_EQUAL_STRING("zone", parse(R"({"ssid":"Home","pass":"","key":""})"));
}

static void test_board_without_a_key_must_be_given_one() {
    TEST_ASSERT_EQUAL_STRING("key", parse(R"({"ssid":"Home","pass":"","key":"","zone":"UTC"})", false));
    TEST_ASSERT_NULL(parse(R"({"ssid":"Home","pass":"","key":"jgl_x","zone":"UTC"})", false));
}

static void test_lines_are_recognised_only_at_the_start() {
    const char* payload = nullptr;
    TEST_ASSERT_EQUAL(SerialCommand::Hello, jgl_serial_command("JGL:HELLO", &payload));
    TEST_ASSERT_EQUAL(SerialCommand::Hello, jgl_serial_command("JGL:HELLO\r", &payload));
    TEST_ASSERT_EQUAL(SerialCommand::Set, jgl_serial_command("JGL:SET {\"a\":1}", &payload));
    TEST_ASSERT_EQUAL_STRING("{\"a\":1}", payload);
    TEST_ASSERT_EQUAL(SerialCommand::None, jgl_serial_command("x JGL:HELLO", &payload));
    TEST_ASSERT_EQUAL(SerialCommand::None, jgl_serial_command("JGL:DUMP", &payload));
    TEST_ASSERT_EQUAL(SerialCommand::None, jgl_serial_command("", &payload));
}

static void test_server_is_optional_and_checked() {
    SetupRequest r;
    // Left out: keep the server the board already has.
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"Home","pass":"","key":"","zone":"UTC"})", true, false, BOARD_HOST, &r));
    TEST_ASSERT_EQUAL_STRING("", r.host);
    TEST_ASSERT_NULL(jgl_parse_setup(
        R"({"ssid":"Home","pass":"","key":"jgl_newkey","zone":"UTC","host":"api.example.com"})", true, false, BOARD_HOST, &r));
    TEST_ASSERT_EQUAL_STRING("api.example.com", r.host);
    // A bare host name only: no scheme, path, port, spaces or capitals, and it needs a dot.
    const char* bad[] = {"", "https://api.getjuggling.com", "api.getjuggling.com/x", "api.getjuggling.com:443",
                         "api getjuggling.com", "API.getjuggling.com", "localhost", ".getjuggling.com",
                         "api.getjuggling.com.", "-api.getjuggling.com",
                         "a234567890123456789012345678901234567890123456789012345678901234.com"};
    for (const char* h : bad) {
        char json[200];
        snprintf(json, sizeof json, R"({"ssid":"Home","pass":"","key":"","zone":"UTC","host":"%s"})", h);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("host", parse(json), h);
    }
    TEST_ASSERT_EQUAL_STRING("host", parse(R"({"ssid":"Home","pass":"","key":"","zone":"UTC","host":5})"));
}

static void test_scan_is_asked_for_and_each_network_is_one_line() {
    const char* payload = nullptr;
    TEST_ASSERT_EQUAL(SerialCommand::Scan, jgl_serial_command("JGL:SCAN", &payload));
    TEST_ASSERT_EQUAL(SerialCommand::Scan, jgl_serial_command("JGL:SCAN\r", &payload));
    TEST_ASSERT_EQUAL(SerialCommand::None, jgl_serial_command("JGL:SCANNER", &payload));
    char line[160];
    TEST_ASSERT_TRUE(jgl_net_line("Home \"5\"\\x", -48, false, line, sizeof line));
    TEST_ASSERT_EQUAL_STRING(R"(JGL:NET {"ssid":"Home \"5\"\\x","rssi":-48,"open":false})", line);
    char tiny[10];
    TEST_ASSERT_FALSE(jgl_net_line("Home", -48, true, tiny, sizeof tiny));
}

static void test_blank_wifi_name_keeps_the_saved_wifi() {
    SetupRequest r;
    // A new key or server only: the board keeps its Wi-Fi, and the password is not looked at.
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"","pass":"","key":"jgl_new","zone":"UTC"})", true, true, BOARD_HOST, &r));
    TEST_ASSERT_EQUAL_STRING("", r.ssid);
    TEST_ASSERT_EQUAL_STRING("jgl_new", r.key);
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"","pass":"short","key":"","zone":"UTC"})", true, true, BOARD_HOST, &r));
    TEST_ASSERT_EQUAL_STRING("", r.pass);
    // Nothing saved to keep: the name is needed.
    TEST_ASSERT_EQUAL_STRING("ssid", parse(R"({"ssid":"","pass":"","key":"","zone":"UTC"})", true, false));
}

static void test_review_pasted_key_is_trimmed() {
    SetupRequest r;
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"Home","pass":"","key":" jgl_abc \t","zone":"UTC"})", true, false, BOARD_HOST, &r));
    TEST_ASSERT_EQUAL_STRING("jgl_abc", r.key);
    TEST_ASSERT_EQUAL_STRING("key", parse(R"({"ssid":"Home","pass":"","key":"   ","zone":"UTC"})", false));
}

static void test_review_api_status_words() {
    TEST_ASSERT_EQUAL_STRING("ok", jgl_api_status_word(200));
    TEST_ASSERT_EQUAL_STRING("refused", jgl_api_status_word(401));
    TEST_ASSERT_EQUAL_STRING("forbidden", jgl_api_status_word(403));
    TEST_ASSERT_EQUAL_STRING("busy", jgl_api_status_word(429));
    TEST_ASSERT_NULL(jgl_api_status_word(500));   // reported as "error <code>"
}

// Security review 2026-12-19: a saved key must never follow the display to another server.
static void test_review_new_server_needs_the_key_again() {
    SetupRequest r;
    const char* to_other = R"({"ssid":"","key":"","zone":"UTC","host":"api.example.com"})";
    TEST_ASSERT_EQUAL_STRING("host_key", jgl_parse_setup(to_other, true, true, BOARD_HOST, &r));
    // The same server, or none given, keeps the key as before.
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"","key":"","zone":"UTC","host":"api.getjuggling.com"})", true, true, BOARD_HOST, &r));
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"","key":"","zone":"UTC"})", true, true, BOARD_HOST, &r));
    // A board saved with capitals by an older setup page still counts as the same server.
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"","key":"","zone":"UTC","host":"api.getjuggling.com"})", true, true, "API.getjuggling.com", &r));
    // With a key in the request, moving is fine.
    TEST_ASSERT_NULL(jgl_parse_setup(R"({"ssid":"","key":"jgl_k","zone":"UTC","host":"api.example.com"})", true, true, BOARD_HOST, &r));
}

static void test_review_key_survives_host() {
    TEST_ASSERT_TRUE(jgl_key_survives_host("api.getjuggling.com", ""));
    TEST_ASSERT_TRUE(jgl_key_survives_host("api.getjuggling.com", "api.getjuggling.com"));
    TEST_ASSERT_TRUE(jgl_key_survives_host("Api.GetJuggling.com", "api.getjuggling.com"));
    TEST_ASSERT_FALSE(jgl_key_survives_host("api.getjuggling.com", "api.example.com"));
    TEST_ASSERT_FALSE(jgl_key_survives_host("api.getjuggling.com", "evil.example.com"));
}

static void test_review_phone_host_is_lowercased_then_checked() {
    char h[64];
    strcpy(h, "  API.Example.com ");
    TEST_ASSERT_TRUE(jgl_normalise_host(h));
    TEST_ASSERT_EQUAL_STRING("api.example.com", h);
    strcpy(h, "https://evil.example.com/x");
    TEST_ASSERT_FALSE(jgl_normalise_host(h));
    strcpy(h, "");
    TEST_ASSERT_FALSE(jgl_normalise_host(h));
}

static uint32_t counter_state;
static uint32_t counter() { return counter_state++; }
static uint32_t big_steps() { counter_state += 0x9E3779B9u; return counter_state; }

static void test_review_setup_wifi_password_is_made_fresh() {
    char a[JGL_AP_PASSWORD_LEN + 1], b[JGL_AP_PASSWORD_LEN + 1];
    counter_state = 0;
    TEST_ASSERT_TRUE(jgl_make_ap_password(counter, a, sizeof a));
    TEST_ASSERT_EQUAL_UINT(JGL_AP_PASSWORD_LEN, strlen(a));
    TEST_ASSERT_TRUE(strlen(a) >= 8);   // WPA2's minimum
    for (const char* c = a; *c; c++) TEST_ASSERT_NOT_NULL_MESSAGE(strchr(JGL_AP_PASSWORD_CHARS, *c), a);
    counter_state = 7;
    TEST_ASSERT_TRUE(jgl_make_ap_password(big_steps, b, sizeof b));
    TEST_ASSERT_TRUE(strcmp(a, b) != 0);
    // Easy to read off a small screen and type on a phone: no 0/O, 1/l/I, no capitals.
    TEST_ASSERT_NULL(strpbrk(JGL_AP_PASSWORD_CHARS, "0O1lIABCDEFGHJKLMNPQRSTUVWXYZ"));
    // Too small a buffer is refused rather than cut short.
    char tiny[4];
    TEST_ASSERT_FALSE(jgl_make_ap_password(counter, tiny, sizeof tiny));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_good_request_is_read_whole);
    RUN_TEST(test_open_network_and_kept_key);
    RUN_TEST(test_each_bad_field_is_named);
    RUN_TEST(test_board_without_a_key_must_be_given_one);
    RUN_TEST(test_lines_are_recognised_only_at_the_start);
    RUN_TEST(test_server_is_optional_and_checked);
    RUN_TEST(test_scan_is_asked_for_and_each_network_is_one_line);
    RUN_TEST(test_blank_wifi_name_keeps_the_saved_wifi);
    RUN_TEST(test_review_pasted_key_is_trimmed);
    RUN_TEST(test_review_api_status_words);
    RUN_TEST(test_review_new_server_needs_the_key_again);
    RUN_TEST(test_review_key_survives_host);
    RUN_TEST(test_review_phone_host_is_lowercased_then_checked);
    RUN_TEST(test_review_setup_wifi_password_is_made_fresh);
    return UNITY_END();
}
