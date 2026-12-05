// WiFi : délais du mode de récupération, nom du point d'accès, page de réglage,
// réseaux enregistrés.
#include <string.h>
#include <unity.h>

#include <string>

#include "net/portal_page.h"
#include "net/wifi_recovery.h"
#include "net/wifi_store.h"

using net::Recovery;
using Action = net::Recovery::Action;

constexpr uint32_t kMin = 60 * 1000;
constexpr uint32_t kAp = net::kApAfterMs;  // 2 min

void test_ap_after_two_minutes_without_network() {
    TEST_ASSERT_EQUAL(2 * kMin, kAp);
    Recovery r;
    TEST_ASSERT_EQUAL(Action::None, r.update(0, false, true));
    TEST_ASSERT_EQUAL(Action::None, r.update(kAp - 1, false, true));
    TEST_ASSERT_FALSE(r.ap_active());
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(kAp, false, true));
    TEST_ASSERT_TRUE(r.ap_active());
    TEST_ASSERT_EQUAL(Action::None, r.update(kAp + 10, false, true));
}

void test_ap_at_once_without_credentials() {
    Recovery r;
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(1000, false, false));
    TEST_ASSERT_TRUE(r.ap_active());
}

void test_loss_restarts_the_delay() {
    Recovery r;
    r.update(0, false, true);
    TEST_ASSERT_EQUAL(Action::None, r.update(kAp - 1, true, true));    // connecté juste avant le délai
    TEST_ASSERT_EQUAL(Action::None, r.update(10 * kMin, false, true)); // perdu à 10 min
    TEST_ASSERT_EQUAL(Action::None, r.update(10 * kMin + kAp - 1, false, true));
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(10 * kMin + kAp, false, true));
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
    r.update(kAp, false, true);                    // point d'accès ouvert, retest prévu 1 min après
    r.page_used(kAp + 50000);                      // page ouverte 50 s après
    TEST_ASSERT_EQUAL(Action::None, r.update(kAp + kMin, false, true));
    TEST_ASSERT_EQUAL(Action::None, r.update(kAp + 2 * kMin + 49000, false, true));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(kAp + 2 * kMin + 50000, false, true));
    r.page_used(kAp + 2 * kMin + 51000);           // n'avance jamais un retest déjà plus tardif
    r.page_used(kAp + 2 * kMin + 52000);
    TEST_ASSERT_EQUAL(Action::Retest, r.update(kAp + 4 * kMin + 52000, false, true));
}

void test_millis_overflow() {
    Recovery r;
    const uint32_t t0 = 0xFFFFFFFFu - kMin;
    r.update(t0, false, true);
    TEST_ASSERT_EQUAL(Action::None, r.update(t0 + kAp - 1, false, true));  // a débordé
    TEST_ASSERT_EQUAL(Action::StartAp, r.update(t0 + kAp, false, true));
    TEST_ASSERT_EQUAL(Action::Retest, r.update(t0 + kAp + kMin, false, true));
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
    info.known = {"Chez \"moi\" <&>", "Bureau"};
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
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "&lt;&amp;&gt;</b> (par défaut), <b>Bureau</b>"));
    TEST_ASSERT_NOT_NULL(strstr(page.c_str(), "value=\"Chez &quot;moi&quot; &lt;&amp;&gt;\""));  // pré-rempli
}

// ---------- Réseaux enregistrés ----------

void test_store_put_first_orders_and_replaces() {
    net::NetworkList l;
    TEST_ASSERT_TRUE(l.put_first("A", "pa"));
    TEST_ASSERT_TRUE(l.put_first("B", "pb"));
    TEST_ASSERT_TRUE(l.put_first("C", "pc"));
    TEST_ASSERT_EQUAL_STRING("C", l.all()[0].ssid.c_str());  // le dernier mis en tête = par défaut
    TEST_ASSERT_TRUE(l.put_first("A", "pa2"));                // A revient en tête, nouveau mot de passe
    TEST_ASSERT_EQUAL(3, l.all().size());
    TEST_ASSERT_EQUAL_STRING("A", l.all()[0].ssid.c_str());
    TEST_ASSERT_EQUAL_STRING("pa2", l.all()[0].pass.c_str());
    TEST_ASSERT_EQUAL_STRING("C", l.all()[1].ssid.c_str());
    TEST_ASSERT_FALSE(l.put_first("A", "pa2"));               // déjà par défaut : rien ne change
}

void test_store_keeps_at_most_eight() {
    net::NetworkList l;
    for (int i = 0; i < 10; ++i) l.put_first("N" + std::to_string(i), "motdepasse");
    TEST_ASSERT_EQUAL(net::kMaxNetworks, l.all().size());
    TEST_ASSERT_EQUAL_STRING("N9", l.all()[0].ssid.c_str());
    TEST_ASSERT_EQUAL(-1, l.index_of("N0"));  // le moins récent est oublié
    TEST_ASSERT_EQUAL(-1, l.index_of("N1"));
}

void test_store_add_last_only_if_absent() {
    net::NetworkList l;
    l.put_first("A", "pa");
    l.add_last("S", "ps");
    l.add_last("A", "autre");
    l.add_last("", "x");
    TEST_ASSERT_EQUAL(2, l.all().size());
    TEST_ASSERT_EQUAL_STRING("pa", l.find("A")->pass.c_str());
    TEST_ASSERT_EQUAL_STRING("S", l.all()[1].ssid.c_str());
    TEST_ASSERT_NULL(l.find("Z"));
}

void test_store_candidates_follow_priority_not_signal() {
    net::NetworkList l;
    l.put_first("C", "");
    l.put_first("B", "");
    l.put_first("A", "");  // ordre : A (par défaut), B, C
    const std::vector<std::string> visible = {"C", "Voisin", "B"};  // du plus fort au plus faible
    const std::vector<size_t> c = l.candidates(visible);
    TEST_ASSERT_EQUAL(2, c.size());
    TEST_ASSERT_EQUAL(1, c[0]);  // B avant C : priorité de la liste, pas force du signal
    TEST_ASSERT_EQUAL(2, c[1]);
    TEST_ASSERT_EQUAL(0, l.candidates({"Voisin"}).size());
}

void test_store_json_round_trip() {
    net::NetworkList l;
    l.put_first("Ouvert", "");
    l.put_first("Chez \"moi\" é", "mot de passe");
    const std::string json = l.to_json();
    net::NetworkList m;
    TEST_ASSERT_TRUE(m.from_json(json.c_str(), json.size()));
    TEST_ASSERT_EQUAL(2, m.all().size());
    TEST_ASSERT_EQUAL_STRING("Chez \"moi\" é", m.all()[0].ssid.c_str());
    TEST_ASSERT_EQUAL_STRING("mot de passe", m.all()[0].pass.c_str());
    TEST_ASSERT_EQUAL_STRING("", m.all()[1].pass.c_str());
    TEST_ASSERT_EQUAL_STRING(json.c_str(), m.to_json().c_str());

    const char bad[] = "{\"nets\": [";
    TEST_ASSERT_FALSE(m.from_json(bad, sizeof(bad) - 1));
    TEST_ASSERT_TRUE(m.empty());
    const char dup[] = R"({"nets":[{"s":"A","p":"1"},{"s":""},{"s":"A","p":"2"},{"s":"B"}]})";
    TEST_ASSERT_TRUE(m.from_json(dup, sizeof(dup) - 1));
    TEST_ASSERT_EQUAL(2, m.all().size());
    TEST_ASSERT_EQUAL_STRING("1", m.find("A")->pass.c_str());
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
    RUN_TEST(test_ap_after_two_minutes_without_network);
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
    RUN_TEST(test_store_put_first_orders_and_replaces);
    RUN_TEST(test_store_keeps_at_most_eight);
    RUN_TEST(test_store_add_last_only_if_absent);
    RUN_TEST(test_store_candidates_follow_priority_not_signal);
    RUN_TEST(test_store_json_round_trip);
    return UNITY_END();
}
