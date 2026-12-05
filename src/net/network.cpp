#include "network.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <freertos/semphr.h>
#include <nvs.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "net/portal_page.h"
#include "net/wifi_recovery.h"
#include "net/wifi_store.h"
#include "sensors/sensors.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "include/secrets.h absent : réseau à saisir sur la page du point d'accès"
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif
#ifndef WIFI_AP_PASSWORD
#warning "WIFI_AP_PASSWORD absent de include/secrets.h : mot de passe par défaut du point d'accès"
#define WIFI_AP_PASSWORD "demonstrateur"
#endif
#ifndef LOCAL_TZ
#define LOCAL_TZ "CET-1CEST,M3.5.0,M10.5.0/3"
#endif
static_assert(sizeof(WIFI_AP_PASSWORD) - 1 >= 8 && sizeof(WIFI_AP_PASSWORD) - 1 <= 63,
              "WIFI_AP_PASSWORD : 8 à 63 caractères (WPA2)");

namespace net {
namespace {

constexpr const char *TAG = "net";
constexpr uint32_t kRefreshOkMs = 10 * 60 * 1000;   // relevé toutes les 10 min
constexpr uint32_t kRetryMs = 30 * 1000;            // nouvel essai après un échec
constexpr uint32_t kRtcResyncMs = 6 * 3600 * 1000;  // remise à l'heure du PCF85063
constexpr uint32_t kTryConnectMs = 15 * 1000;       // essai d'un réseau
constexpr uint8_t kMaxRetries = 2;                  // relances par essai après un refus
constexpr uint32_t kScanMsPerChannel = 300;         // balayage ~4 s : un signal faible peut manquer à 120 ms
constexpr uint32_t kRescanMs = 10 * 1000;           // aucun réseau enregistré visible : nouveau balayage
constexpr uint32_t kDefaultAfterMs = 60 * 1000;     // connecté depuis 1 min : réseau par défaut
constexpr size_t kMaxVisible = 12;                  // réseaux proposés sur la page
constexpr const char *kNvsNamespace = "demo_wifi";
constexpr const char *kNvsKey = "nets";             // NetworkList::to_json()

portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;
Status s_status;
SemaphoreHandle_t s_weather_mutex = nullptr;
weather::Report s_report;
volatile bool s_refresh_request = false;
volatile bool s_ntp_event = false;
volatile bool s_force_ap = false;
volatile bool s_scan_request = false;  // commande série s
volatile bool s_sta_refused = false;  // déconnexion signalée par le pilote depuis le dernier begin()

// Déconnexions du pilote (tâche des événements Arduino). Les départs volontaires
// (nos WiFi.disconnect()) ne comptent pas comme un refus. Après la toute première
// déconnexion depuis le démarrage, le core relance seul (STA.cpp, first_connect) :
// relancer aussi échouerait (« sta is connecting, cannot set config »).
void on_sta_disconnected(arduino_event_id_t, arduino_event_info_t info) {
    static bool core_retry_done = false;
    const uint8_t reason = info.wifi_sta_disconnected.reason;
    if (reason == WIFI_REASON_ASSOC_LEAVE) return;
    if (!core_retry_done) {
        core_retry_done = true;
        return;
    }
    if (reason != WIFI_REASON_STA_LEAVING) s_sta_refused = true;
}

// Essai d'un réseau. Le pilote ne relance de lui-même qu'au tout premier essai du
// démarrage, or le routeur refuse parfois la première authentification d'un signal
// faible (AUTH_FAIL) : jusqu'à kMaxRetries relances pendant kTryConnectMs.
struct Attempt {
    WifiNetwork net;
    uint32_t started = 0;
    uint32_t last_begin = 0;
    uint8_t retries = 0;

    void begin(const WifiNetwork &n) {
        net = n;
        retries = 0;
        started = last_begin = millis();
        s_sta_refused = false;
        WiFi.begin(net.ssid.c_str(), net.pass.empty() ? nullptr : net.pass.c_str());
    }
    // `now` peut précéder begin() (lu en début de boucle) : écarts signés, sinon la
    // soustraction déborde et l'essai paraît fini aussitôt commencé.
    void poll(uint32_t now) {
        if (!s_sta_refused || retries >= kMaxRetries || static_cast<int32_t>(now - last_begin) < 1000) return;
        s_sta_refused = false;
        ++retries;
        last_begin = now;
        WiFi.begin(net.ssid.c_str(), net.pass.empty() ? nullptr : net.pass.c_str());
    }
    bool expired(uint32_t now) const { return static_cast<int32_t>(now - started) >= static_cast<int32_t>(kTryConnectMs); }
};

// État propre à la tâche réseau (les gestionnaires de la page y tournent aussi)
NetworkList s_nets;           // réseaux enregistrés, par défaut d'abord (+ secrets.h en dernier)
std::string s_saved_json;     // contenu de la NVS : on n'écrit que ce qui change
std::string s_current;        // réseau connecté, ou en cours d'essai
std::vector<size_t> s_queue;  // réseaux visibles restant à essayer (indices dans s_nets)
bool s_trying = false;        // essai en cours (hors point d'accès)
Attempt s_attempt;
uint32_t s_next_scan = 0;
bool s_none_logged = false;   // « aucun réseau visible » déjà écrit au journal
Recovery s_recovery;
char s_ap_ssid[33] = "";
WebServer s_web(80);
DNSServer s_dns;
std::vector<std::string> s_visible;  // dernier balayage, du plus fort au plus faible (pour la page)
std::string s_portal_msg;            // résultat du dernier essai, pour la page
bool s_portal_msg_err = false;
bool s_pending = false;              // réseau saisi sur la page, à essayer
std::string s_pending_ssid, s_pending_pass;
uint32_t s_pending_at = 0;

void on_ntp_sync(struct timeval *) { s_ntp_event = true; }

// ---------- Réseaux enregistrés : NVS, plus celui de secrets.h ----------

bool nvs_read(nvs_handle_t h, const char *key, std::string &out) {
    size_t len = 0;
    if (nvs_get_str(h, key, nullptr, &len) != ESP_OK || len == 0) return false;
    out.assign(len, '\0');
    if (nvs_get_str(h, key, &out[0], &len) != ESP_OK) return false;
    out.resize(len - 1);  // sans le zéro final
    return true;
}

void load_networks() {
    nvs_handle_t h;
    // Lecture seule : rien n'est écrit en flash au démarrage (voir save_networks)
    if (nvs_open(kNvsNamespace, NVS_READONLY, &h) == ESP_OK) {
        std::string json;
        if (nvs_read(h, kNvsKey, json)) {
            if (s_nets.from_json(json.c_str(), json.size())) {
                s_saved_json = json;
            } else {
                Serial.println("[net] ERREUR : liste des réseaux illisible en NVS, ignorée");
            }
        }
        nvs_close(h);
    }
    s_nets.add_last(WIFI_SSID, WIFI_PASSWORD);  // réseau de secrets.h, s'il n'y est pas
    if (s_nets.empty()) {
        Serial.println("[net] Aucun réseau WiFi connu : point d'accès tout de suite");
        return;
    }
    std::string names;
    for (const WifiNetwork &n : s_nets.all()) names += (names.empty() ? "" : ", ") + n.ssid;
    Serial.printf("[net] Réseaux connus, par défaut d'abord : %s\n", names.c_str());
}

enum class Saved : uint8_t { Unchanged, Written, Failed };

// Écriture en flash : le cache est coupé et l'interruption qui alimente l'écran
// attend. Rare : un réseau saisi sur la page (suivi d'un redémarrage), ou un autre
// réseau qui devient celui par défaut.
Saved save_networks() {
    const std::string json = s_nets.to_json();
    if (json == s_saved_json) return Saved::Unchanged;
    nvs_handle_t h;
    if (nvs_open(kNvsNamespace, NVS_READWRITE, &h) != ESP_OK) return Saved::Failed;
    const bool ok = nvs_set_str(h, kNvsKey, json.c_str()) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok) return Saved::Failed;
    s_saved_json = json;
    return Saved::Written;
}

// ---------- État publié pour l'interface ----------

void update_status() {
    Status st;
    {
        portENTER_CRITICAL(&s_status_lock);
        st = s_status;
        portEXIT_CRITICAL(&s_status_lock);
    }
    const bool connected = WiFi.status() == WL_CONNECTED;
    const bool ap = s_recovery.ap_active();
    st.state = connected ? State::Connected : ap ? State::AccessPoint : State::Connecting;
    st.rssi = connected ? WiFi.RSSI() : 0;
    const std::string &shown = !s_current.empty() || s_nets.empty() ? s_current : s_nets.all()[0].ssid;
    strlcpy(st.ssid, shown.c_str(), sizeof(st.ssid));
    strlcpy(st.ap_ssid, s_ap_ssid, sizeof(st.ap_ssid));
    const String ip = connected ? WiFi.localIP().toString() : ap ? WiFi.softAPIP().toString() : String("-");
    strlcpy(st.ip, ip.c_str(), sizeof(st.ip));
    strlcpy(st.mac, WiFi.macAddress().c_str(), sizeof(st.mac));
    portENTER_CRITICAL(&s_status_lock);
    s_status = st;
    portEXIT_CRITICAL(&s_status_lock);
}

void count_weather(bool ok) {
    portENTER_CRITICAL(&s_status_lock);
    if (ok) ++s_status.weather_ok; else ++s_status.weather_fail;
    portEXIT_CRITICAL(&s_status_lock);
}

// ---------- Point d'accès et page de réglage ----------

void send_html(int code, const std::string &page) {
    s_web.sendHeader("Cache-Control", "no-store");
    s_web.send(code, "text/html; charset=utf-8", String(page.c_str()));
}

void send_form() {
    s_recovery.page_used(millis());
    portal::FormInfo info;
    info.device = s_ap_ssid;
    for (const WifiNetwork &n : s_nets.all()) info.known.push_back(n.ssid);
    info.message = s_portal_msg;
    info.message_is_error = s_portal_msg_err;
    info.visible = s_visible;
    send_html(200, portal::form_page(info));
}

void handle_save() {
    s_recovery.page_used(millis());
    const std::string ssid = s_web.arg("ssid").c_str();
    const std::string pass = s_web.arg("password").c_str();
    if (const char *err = portal::check_credentials(ssid, pass)) {
        s_portal_msg = err;
        s_portal_msg_err = true;
        send_form();
        return;
    }
    s_pending_ssid = ssid;
    s_pending_pass = pass;
    s_pending = true;
    s_pending_at = millis();
    send_html(200, portal::connecting_page(ssid));
}

// Toute autre adresse renvoie vers la page : les téléphones, dont le test de
// connexion Internet est détourné par le DNS, l'ouvrent d'eux-mêmes.
void handle_other() {
    s_web.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    s_web.send(302, "text/plain", "");
}

void serve_portal() {
    if (!s_recovery.ap_active()) return;
    s_dns.processNextRequest();
    s_web.handleClient();
}

// Balaye les canaux (~4 s) : réseaux vus, du plus fort au plus faible. Les
// premiers sont gardés pour la page.
std::vector<std::string> scan_networks() {
    const int16_t n = WiFi.scanNetworks(false, false, false, kScanMsPerChannel);
    std::vector<std::pair<int32_t, std::string>> found;
    for (int16_t i = 0; i < n; ++i) {
        std::string ssid = WiFi.SSID(i).c_str();
        if (!ssid.empty()) found.emplace_back(WiFi.RSSI(i), std::move(ssid));
    }
    WiFi.scanDelete();
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    std::vector<std::string> visible;
    for (const auto &f : found) {
        if (std::find(visible.begin(), visible.end(), f.second) == visible.end()) visible.push_back(f.second);
    }
    s_visible.assign(visible.begin(), visible.begin() + std::min(visible.size(), kMaxVisible));
    return visible;
}

// Liste au journal les réseaux vus (commande série s, diagnostic). La puce ne voit
// que la bande 2,4 GHz : un réseau en 5 GHz seulement n'apparaît pas.
void log_scan() {
    const int16_t n = WiFi.scanNetworks(false, false, false, kScanMsPerChannel);
    if (n < 0) {
        Serial.printf("[net] Balayage impossible (%d), réessayer\n", n);
        return;
    }
    Serial.printf("[net] Balayage : %d réseau(x) vu(s), bande 2,4 GHz\n", n);
    for (int16_t i = 0; i < n; ++i) {
        Serial.printf("[net]   « %s » %ld dBm, canal %ld%s\n", WiFi.SSID(i).c_str(), static_cast<long>(WiFi.RSSI(i)),
                      static_cast<long>(WiFi.channel(i)), WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? ", ouvert" : "");
    }
    WiFi.scanDelete();
}

// ---------- Connexion hors point d'accès ----------

void begin_network(const WifiNetwork &n) {
    s_current = n.ssid;
    WiFi.disconnect();
    s_attempt.begin(n);
    s_trying = true;
    Serial.printf("[net] Essai de « %s »…\n", n.ssid.c_str());
}

// Non connecté, point d'accès fermé : essaie un à un les réseaux enregistrés
// visibles, le réseau par défaut d'abord, chacun kTryConnectMs ; puis rebalaye.
void sta_step(uint32_t now) {
    if (s_trying) {
        s_attempt.poll(now);
        if (!s_attempt.expired(now)) return;
        s_trying = false;
        WiFi.disconnect();
        Serial.printf("[net] « %s » : pas de connexion (%u relance(s))\n", s_current.c_str(),
                      static_cast<unsigned>(s_attempt.retries));
    }
    if (s_queue.empty()) {
        if (static_cast<int32_t>(now - s_next_scan) < 0) return;
        const std::vector<std::string> visible = scan_networks();
        s_queue = s_nets.candidates(visible);
        s_next_scan = millis() + kRescanMs;
        if (s_queue.empty()) {
            if (!s_none_logged) {
                Serial.printf("[net] Aucun réseau enregistré visible (%u réseaux vus), nouveau balayage toutes les %lu s\n",
                              static_cast<unsigned>(visible.size()), static_cast<unsigned long>(kRescanMs / 1000));
                s_none_logged = true;
            }
            return;
        }
        s_none_logged = false;
    }
    const size_t idx = s_queue.front();
    s_queue.erase(s_queue.begin());
    begin_network(s_nets.all()[idx]);
}

// Connecté depuis kDefaultAfterMs : ce réseau devient celui par défaut (premier
// essayé au prochain démarrage), et la liste est enregistrée si elle a changé.
void make_default(const std::string &ssid) {
    const WifiNetwork *found = s_nets.find(ssid);
    if (!found) return;
    const WifiNetwork n = *found;  // copie : put_first réordonne la liste
    s_nets.put_first(n.ssid, n.pass);
    switch (save_networks()) {
        case Saved::Written:
            Serial.printf("[net] « %s » connecté depuis 1 min : réseau par défaut, liste enregistrée (%u réseaux)\n",
                          n.ssid.c_str(), static_cast<unsigned>(s_nets.all().size()));
            break;
        case Saved::Failed:
            Serial.println("[net] ERREUR : liste des réseaux non enregistrée (NVS)");
            break;
        case Saved::Unchanged: break;
    }
}

// ---------- Point d'accès ----------

// Essaie un réseau sans fermer le point d'accès ; rend l'état final
wl_status_t try_connect(const std::string &ssid, const std::string &pass) {
    Attempt a;
    a.begin(WifiNetwork{ssid, pass});
    wl_status_t st = WiFi.status();
    while (!a.expired(millis())) {
        st = WiFi.status();
        if (st == WL_CONNECTED) return st;
        a.poll(millis());
        serve_portal();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    WiFi.disconnect();  // arrête l'essai, le point d'accès reste
    return st;
}

void start_ap() {
    s_trying = false;
    s_queue.clear();
    WiFi.disconnect();
    for (int i = 0; i < 50 && WiFi.status() == WL_CONNECTED; ++i) vTaskDelay(pdMS_TO_TICKS(20));
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(s_ap_ssid, WIFI_AP_PASSWORD);
    s_dns.start(53, "*", WiFi.softAPIP());
    s_web.begin();
    s_portal_msg.clear();
    Serial.printf("[net] Point d'accès « %s » ouvert, page http://%s\n", s_ap_ssid,
                  WiFi.softAPIP().toString().c_str());
    scan_networks();  // liste des réseaux pour la page
}

void stop_ap() {
    s_web.stop();
    s_dns.stop();
    WiFi.softAPdisconnect(true);
    s_visible.clear();
    Serial.printf("[net] Réseau « %s » retrouvé : point d'accès fermé\n", s_current.c_str());
}

// Retest de chaque minute : un réseau enregistré est-il revenu ? Ceux qui sont
// visibles sont essayés dans l'ordre de la liste.
void retest() {
    const std::vector<std::string> visible = scan_networks();
    if (s_nets.empty()) return;
    const std::vector<size_t> cands = s_nets.candidates(visible);
    if (cands.empty()) {
        Serial.printf("[net] Retest : aucun réseau enregistré visible (%u réseaux vus)\n",
                      static_cast<unsigned>(visible.size()));
        return;
    }
    for (const size_t idx : cands) {
        const WifiNetwork n = s_nets.all()[idx];
        Serial.printf("[net] Retest : « %s » visible, connexion…\n", n.ssid.c_str());
        if (try_connect(n.ssid, n.pass) == WL_CONNECTED) {
            s_current = n.ssid;
            return;
        }
        Serial.printf("[net] Retest : connexion à « %s » refusée\n", n.ssid.c_str());
    }
}

// Réseau saisi sur la page : essayé avant d'être enregistré
void try_pending() {
    s_pending = false;
    const std::string ssid = std::move(s_pending_ssid);
    std::string pass = std::move(s_pending_pass);
    s_pending_ssid.clear();
    s_pending_pass.clear();
    Serial.printf("[net] Page : essai du réseau « %s »…\n", ssid.c_str());
    const wl_status_t st = try_connect(ssid, pass);
    if (st == WL_CONNECTED) {
        s_current = ssid;
        s_nets.put_first(ssid, pass);  // réseau choisi : celui par défaut
        switch (save_networks()) {
            case Saved::Written:
                Serial.printf("[net] Réseau « %s » enregistré : redémarrage\n", ssid.c_str());
                Serial.flush();
                delay(200);
                ESP.restart();
                break;
            case Saved::Unchanged: break;  // déjà le réseau par défaut, même mot de passe
            case Saved::Failed:
                // Le réseau sert jusqu'au prochain démarrage
                Serial.printf("[net] ERREUR : réseau « %s » non enregistré (NVS)\n", ssid.c_str());
                break;
        }
        return;
    }
    s_portal_msg = "Connexion à « " + ssid + " » impossible : " +
                   (st == WL_NO_SSID_AVAIL ? "réseau introuvable." : "refusée (mot de passe ?).");
    s_portal_msg_err = true;
    Serial.printf("[net] Page : %s\n", s_portal_msg.c_str());
    std::fill(pass.begin(), pass.end(), '\0');
}

// ---------- Météo ----------

bool fetch_weather() {
    // Nouvelles villes tirées au sort à chaque relevé (esp_random : vrai hasard, radio active)
    uint32_t r[weather::kRandomPlaces];
    for (uint32_t &x : r) x = esp_random();
    weather::pick_random_places(r);
    char url[640];
    if (!weather::build_url(url, sizeof(url))) return false;

    // Données publiques, sans secret : le certificat n'est pas vérifié
    // (il faudrait embarquer un magasin de certificats racine).
    NetworkClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(10000);
    if (!http.begin(client, url)) return false;

    const int code = http.GET();
    bool ok = false;
    if (code == HTTP_CODE_OK) {
        const String body = http.getString();
        auto *fresh = new weather::CityWeather[weather::kMaxPlaces];
        const size_t n = weather::parse(body.c_str(), body.length(), fresh);
        if (n > 0) {
            xSemaphoreTake(s_weather_mutex, portMAX_DELAY);
            for (size_t i = 0; i < weather::place_count(); ++i) {
                if (fresh[i].valid) s_report.city[i] = fresh[i];
            }
            s_report.updated_utc = time(nullptr);
            ++s_report.version;
            xSemaphoreGive(s_weather_mutex);
            ok = true;
        }
        Serial.printf("[net] Météo : %u villes, %u octets ; tirées au sort :", (unsigned)n, (unsigned)body.length());
        for (size_t i = weather::city_count(); i < weather::place_count(); ++i) {
            const weather::CityWeather &w = fresh[i];
            const weather::City &c = weather::pool_city(w.pool);
            if (w.valid) Serial.printf(" %s (%s, UTC%+ld)", c.name, c.country, static_cast<long>(w.utc_offset_s / 3600));
        }
        Serial.println();
        delete[] fresh;
    } else {
        ESP_LOGW(TAG, "Météo : HTTP %d (%s)", code, http.errorToString(code).c_str());
    }
    http.end();
    return ok;
}

// ---------- Tâche ----------

void net_task(void *) {
    load_networks();

    // Pas d'écriture des identifiants en flash (NVS) par le pilote WiFi : pendant
    // une écriture flash le cache est coupé et l'interruption qui alimente l'écran attend.
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("ws-s3-lcd316");
    // La tâche choisit elle-même le réseau à essayer (sta_step) : le pilote ne relance
    // pas après certains échecs, et ses essais gêneraient le point d'accès.
    WiFi.setAutoReconnect(false);
    WiFi.onEvent(on_sta_disconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

    uint8_t mac[6];
    WiFi.macAddress(mac);
    ap_ssid(mac, s_ap_ssid, sizeof(s_ap_ssid));

    s_web.on("/", HTTP_GET, send_form);
    s_web.on("/save", HTTP_POST, handle_save);
    s_web.onNotFound(handle_other);

    if (!s_nets.empty()) begin_network(s_nets.all()[0]);  // réseau par défaut, sans balayage

    bool ntp_started = false;
    bool time_synced = false;
    bool was_connected = false;
    bool default_checked = false;
    uint32_t next_fetch = 0, last_rtc_sync = 0, last_status = 0, connected_since = 0;

    for (;;) {
        if (s_scan_request) {
            s_scan_request = false;
            log_scan();
        }

        uint32_t now = millis();
        const bool forced = s_force_ap;
        if (forced) {
            s_force_ap = false;
            s_recovery.force_ap();
        }

        bool connected = WiFi.status() == WL_CONNECTED;
        switch (s_recovery.update(now, connected, !s_nets.empty())) {
            case Recovery::Action::StartAp:
                if (forced) {
                    Serial.println("[net] Point d'accès sur demande (commande a)");
                } else if (!s_nets.empty()) {
                    Serial.printf("[net] Aucun réseau enregistré joignable depuis %u min : point d'accès\n",
                                  static_cast<unsigned>(kApAfterMs / 60000));
                }
                start_ap();
                break;
            case Recovery::Action::StopAp: stop_ap(); break;
            case Recovery::Action::Retest: retest(); break;
            case Recovery::Action::None: break;
        }
        if (s_pending && millis() - s_pending_at >= 500) try_pending();  // la réponse est partie
        serve_portal();

        now = millis();
        connected = WiFi.status() == WL_CONNECTED;
        if (connected != was_connected) {
            was_connected = connected;
            if (connected) {
                s_trying = false;
                s_queue.clear();
                s_none_logged = false;
                s_current = WiFi.SSID().c_str();
                connected_since = now;
                default_checked = false;
                Serial.printf("[net] WiFi connecté à « %s » : IP %s, %d dBm\n", s_current.c_str(),
                              WiFi.localIP().toString().c_str(), WiFi.RSSI());
            } else if (s_recovery.ap_active()) {
                Serial.println("[net] WiFi déconnecté (point d'accès ouvert)");
            } else {
                // Réseau perdu : on le réessaie d'abord, puis les autres (sta_step)
                Serial.printf("[net] WiFi « %s » perdu\n", s_current.c_str());
                if (const WifiNetwork *n = s_nets.find(s_current)) begin_network(*n);
            }
        }
        if (now - last_status >= 500) {
            last_status = now;
            update_status();
        }

        if (!connected && !s_recovery.ap_active() && !s_nets.empty()) sta_step(now);
        if (connected && !default_checked && now - connected_since >= kDefaultAfterMs) {
            default_checked = true;
            make_default(s_current);
        }

        if (connected) {
            if (!ntp_started) {
                sntp_set_time_sync_notification_cb(on_ntp_sync);
                configTzTime(LOCAL_TZ, "pool.ntp.org", "time.cloudflare.com");
                ntp_started = true;
            }
            if (s_ntp_event) {
                s_ntp_event = false;
                if (!time_synced || now - last_rtc_sync >= kRtcResyncMs) {
                    sensors::set_rtc(time(nullptr));
                    last_rtc_sync = now;
                }
                if (!time_synced) {
                    struct tm local;
                    const time_t t = time(nullptr);
                    localtime_r(&t, &local);
                    Serial.printf("[net] Heure NTP : %02d:%02d:%02d\n", local.tm_hour, local.tm_min, local.tm_sec);
                }
                time_synced = true;
                portENTER_CRITICAL(&s_status_lock);
                s_status.time_synced = true;
                portEXIT_CRITICAL(&s_status_lock);
            }
            if (s_refresh_request || static_cast<int32_t>(now - next_fetch) >= 0) {
                s_refresh_request = false;
                const bool ok = fetch_weather();
                count_weather(ok);
                next_fetch = millis() + (ok ? kRefreshOkMs : kRetryMs);
            }
        }
        // Point d'accès ouvert : la page et le DNS doivent répondre vite
        vTaskDelay(pdMS_TO_TICKS(s_recovery.ap_active() ? 10 : 500));
    }
}

}  // namespace

void start() {
    // Fuseau local, aussi utile hors ligne (heure reprise du PCF85063)
    setenv("TZ", LOCAL_TZ, 1);
    tzset();
    s_weather_mutex = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(net_task, "net", 12 * 1024, nullptr, 2, nullptr, 0);  // TLS gourmand en pile
}

Status status() {
    portENTER_CRITICAL(&s_status_lock);
    Status st = s_status;
    portEXIT_CRITICAL(&s_status_lock);
    return st;
}

void weather_snapshot(weather::Report &out) {
    if (!s_weather_mutex) return;
    xSemaphoreTake(s_weather_mutex, portMAX_DELAY);
    out = s_report;
    xSemaphoreGive(s_weather_mutex);
}

uint32_t weather_version() { return s_report.version; }

void refresh_weather() { s_refresh_request = true; }

void force_access_point() { s_force_ap = true; }

void scan_to_log() { s_scan_request = true; }

}  // namespace net
