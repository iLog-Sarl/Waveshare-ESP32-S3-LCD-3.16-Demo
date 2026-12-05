// WiFi : délais du mode de récupération, nom du point d'accès, page de réglage.
#include <string.h>
#include <unity.h>

#include <string>

#include "net/portal_page.h"
#include "net/wifi_recovery.h"

using net::Recovery;
using Action = net::Recovery::Action;

constexpr uint32_t kMin = 60 * 1000;

void test_ap_after_five_minutes_without_network() {
    Recovery r;
    TEST_ASSERT_EQUAL(Action::None, r.update(0, false, true));
    TEST_ASSERT_EQUAL(Action::None, r.update(5 * kMin - 1, false, true));
    TEST_ASSERT_FALSE(r.ap_active());
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(5 * kMin, false, true));
    TEST_ASSERT_TRUE(r.ap_active());
    TEST_ASSERT_EQUAL(Action::None, r.update(5 * kMin + 10, false, true));
}

void test_ap_at_once_without_credentials() {
    Recovery r;
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(1000, false, false));
    TEST_ASSERT_TRUE(r.ap_active());
}

void test_loss_restarts_the_delay() {
    Recovery r;
    r.update(0, false, true);
    TEST_ASSERT_EQUAL(Action::None, r.update(4 * kMin, true, true));  // connecté à 4 min
    TEST_ASSERT_EQUAL(Action::None, r.update(10 * kMin, false, true)); // perdu à 10 min
    TEST_ASSERT_EQUAL(Action::None, r.update(14 * kMin, false, true));
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(15 * kMin, false, true));
}

void test_retest_every_minute_then_stop() {
    Recovery r;
    r.update(0, false, false);  // point d'accès ouvert à 0
    TEST_ASSERT_EQUAL(Action::None, r.update(kMin - 1, false, false));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(kMin, false, false));
    TEST_ASSERT_EQUAL(Action::None, r.update(kMin + 500, false, false));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(2 * kMin, false, false));
    TEST_ASSERT_EQUAL(Action::StopAp, r.update(2 * kMin + 20000, true, true));
    TEST_ASSERT_FALSE(r.ap_active());
    TEST_ASSERT_EQUAL(Action::None, r.update(3 * kMin, true, true));
}

void test_page_use_postpones_retest() {
    Recovery r;
    r.update(0, false, true);
    r.update(5 * kMin, false, true);           // point d'accès ouvert, retest prévu à 6 min
    r.page_used(5 * kMin + 50000);             // page ouverte à 5 min 50 s
    TEST_ASSERT_EQUAL(Action::None, r.update(6 * kMin, false, true));
    TEST_ASSERT_EQUAL(Action::None, r.update(7 * kMin + 49000, false, true));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(7 * kMin + 50000, false, true));
    r.page_used(7 * kMin + 51000);             // n'avance jamais un retest déjà plus tardif
    r.page_used(7 * kMin + 52000);
    TEST_ASSERT_EQUAL(Action::Retest, r.update(9 * kMin + 52000, false, true));
}

void test_millis_overflow() {
    Recovery r;
    const uint32_t t0 = 0xFFFFFFFFu - 2 * kMin;
    r.update(t0, false, true);
    TEST_ASSERT_EQUAL(Action::None, r.update(t0 + 4 * kMin, false, true));  // a débordé
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(t0 + 5 * kMin, false, true));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(t0 + 6 * kMin, false, true));
}

void test_force_ap_even_connected() {
    Recovery r;
    r.update(0, true, true);
    r.force_ap();
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(100, true, true));
    TEST_ASSERT_EQUAL(Action::None, r.update(200, false, true));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(100 + kMin, false, true));
    r.force_ap();  // déjà ouvert : sans effet
    TEST_ASSERT_EQUAL(Action::None, r.update(100 + kMin + 10, false, true));
}

void test_ap_ssid_uses_last_mac_digits() {
    const uint8_t mac[6] = {0x24, 0x58, 0x7C, 0xD1, 0x0A, 0xF3};
    char ssid[33];
    net::ap_ssid(mac, ssid, sizeof(ssid));
    TEST_ASSERT_EQUAL_STRING("DémonstrateurESP32-0AF3", ssid);
    TEST_ASSERT_LESS_OR_EQUAL(32, strlen(ssid));  // limite d'un SSID
}

void test_check_credentials() {
    using net::portal::check_credentials;
    TEST_ASSERT_NULL(check_credentials("Maison", "12345678"));
    TEST_ASSERT_NULL(check_credentials("Ouvert", ""));  // réseau ouvert
    TEST_ASSERT_NOT_NULL(check_credentials("", "12345678"));
    TEST_ASSERT_NOT_NULL(check_credentials(std::string(33, 'a'), "12345678"));
    TEST_ASSERT_NOT_NULL(check_credentials("Maison", "1234567"));
    TEST_ASSERT_NOT_NULL(check_credentials("Maison", std::string(64, 'a')));
}

void test_form_page_escapes_and_lists_networks() {
    net::portal::FormInfo info;
    info.device = "DémonstrateurESP32-0AF3";
    info.known_ssid = "Chez \"moi\" <&>";
    info.message = "Connexion à « X » impossible : réseau introuvable.";
    info.message_is_error = true;
    info.visible = {"Voisin", "Bureau"};
    const std::string page = net::portal::form_page(info);
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "Chez &quot;moi&quot; &lt;&amp;&gt;"));
    TEST_ASSERT_NULL(strstr(page.c_str(), "<&>"));
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "<option value=\"Voisin\">"));
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "class=\"err\""));
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "name=\"password\""));
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "action=\"/save\""));
}

void test_connecting_page_escapes() {
    const std::string page = net::portal::connecting_page("<script>");
    TEST_ASSERT_NULL(strstr(page.c_str(), "<script>"));
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "&lt;script&gt;"));
}

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_ap_after_five_minutes_without_network);
    RUN_TEST(test_ap_at_once_without_credentials);
    RUN_TEST(test_loss_restarts_the_delay);
    RUN_TEST(test_retest_every_minute_then_stop);
    RUN_TEST(test_page_use_postpones_retest);
    RUN_TEST(test_millis_overflow);
    RUN_TEST(test_force_ap_even_connected);
    RUN_TEST(test_ap_ssid_uses_last_mac_digits);
    RUN_TEST(test_check_credentials);
    RUN_TEST(test_form_page_escapes_and_lists_networks);
    RUN_TEST(test_connecting_page_escapes);
    return UNITY_END();
}
