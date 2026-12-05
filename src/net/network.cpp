#include "network.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_log.h>
#include <esp_sntp.h>
#include <freertos/semphr.h>
#include <nvs.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "net/portal_page.h"
#include "net/wifi_recovery.h"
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
constexpr uint32_t kStaRetryMs = 30 * 1000;         // réseau absent : relance de la connexion
constexpr uint32_t kTryConnectMs = 15 * 1000;       // essai depuis le point d'accès
constexpr size_t kMaxVisible = 12;                  // réseaux proposés sur la page
constexpr const char *kNvsNamespace = "demo_wifi";  // réseau saisi sur la page

portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;
Status s_status;
SemaphoreHandle_t s_weather_mutex = nullptr;
weather::Report s_report;
volatile bool s_refresh_request = false;
volatile bool s_ntp_event = false;
volatile bool s_force_ap = false;

// État propre à la tâche réseau (les gestionnaires de la page y tournent aussi)
std::string s_ssid, s_pass;  // réseau connu
Recovery s_recovery;
char s_ap_ssid[33] = "";
WebServer s_web(80);
DNSServer s_dns;
std::vector<std::string> s_visible;  // dernier balayage, du plus fort au plus faible
std::string s_portal_msg;            // résultat du dernier essai, pour la page
bool s_portal_msg_err = false;
bool s_pending = false;              // réseau saisi sur la page, à essayer
std::string s_pending_ssid, s_pending_pass;
uint32_t s_pending_at = 0;

void on_ntp_sync(struct timeval *) { s_ntp_event = true; }

// ---------- Réseau connu : NVS (page du point d'accès), sinon secrets.h ----------

bool nvs_read(nvs_handle_t h, const char *key, std::string &out) {
    size_t len = 0;
    if (nvs_get_str(h, key, nullptr, &len) != ESP_OK || len == 0) return false;
    out.assign(len, '\0');
    if (nvs_get_str(h, key, &out[0], &len) != ESP_OK) return false;
    out.resize(len - 1);  // sans le zéro final
    return true;
}

void load_credentials() {
    const char *from = "include/secrets.h";
    nvs_handle_t h;
    // Lecture seule : rien n'est écrit en flash au démarrage (voir save_credentials)
    if (nvs_open(kNvsNamespace, NVS_READONLY, &h) == ESP_OK) {
        std::string ssid, pass;
        if (nvs_read(h, "ssid", ssid) && !ssid.empty()) {
            nvs_read(h, "pass", pass);
            s_ssid = ssid;
            s_pass = pass;
            from = "page du point d'accès";
        }
        nvs_close(h);
    }
    if (s_ssid.empty()) {
        s_ssid = WIFI_SSID;
        s_pass = WIFI_PASSWORD;
    }
    if (s_ssid.empty()) {
        Serial.println("[net] Aucun réseau WiFi connu : point d'accès tout de suite");
    } else {
        Serial.printf("[net] Réseau connu : « %s » (%s)\n", s_ssid.c_str(), from);
    }
}

// Écriture en flash : le cache est coupé et l'interruption qui alimente l'écran
// attend (image décalée). Faite une fois, juste avant de redémarrer.
bool save_credentials(const std::string &ssid, const std::string &pass) {
    nvs_handle_t h;
    if (nvs_open(kNvsNamespace, NVS_READWRITE, &h) != ESP_OK) return false;
    const bool ok = nvs_set_str(h, "ssid", ssid.c_str()) == ESP_OK &&
                    nvs_set_str(h, "pass", pass.c_str()) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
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
    strlcpy(st.ssid, s_ssid.c_str(), sizeof(st.ssid));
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
    info.known_ssid = s_ssid;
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

// Balaye les canaux (~2 s), garde la liste pour la page ; vrai si le réseau connu est vu
bool scan_networks() {
    const int16_t n = WiFi.scanNetworks(false, false, false, 120);
    std::vector<std::pair<int32_t, std::string>> found;
    bool seen = false;
    for (int16_t i = 0; i < n; ++i) {
        const std::string ssid = WiFi.SSID(i).c_str();
        if (ssid.empty()) continue;
        if (ssid == s_ssid) seen = true;
        found.emplace_back(WiFi.RSSI(i), ssid);
    }
    WiFi.scanDelete();
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    s_visible.clear();
    for (const auto &f : found) {
        if (s_visible.size() >= kMaxVisible) break;
        if (std::find(s_visible.begin(), s_visible.end(), f.second) == s_visible.end()) s_visible.push_back(f.second);
    }
    return seen;
}

// Essaie un réseau sans fermer le point d'accès ; rend l'état final
wl_status_t try_connect(const std::string &ssid, const std::string &pass) {
    WiFi.begin(ssid.c_str(), pass.empty() ? nullptr : pass.c_str());
    const uint32_t t0 = millis();
    wl_status_t st = WiFi.status();
    while (millis() - t0 < kTryConnectMs) {
        st = WiFi.status();
        if (st == WL_CONNECTED) return st;
        serve_portal();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    WiFi.disconnect();  // arrête l'essai, le point d'accès reste
    return st;
}

void start_ap() {
    // Plus d'essais de reconnexion en arrière-plan : ils font changer de canal la
    // radio, que le point d'accès partage. Le retest de chaque minute les remplace.
    WiFi.setAutoReconnect(false);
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
    WiFi.setAutoReconnect(true);
    s_visible.clear();
    Serial.printf("[net] Réseau « %s » retrouvé : point d'accès fermé\n", s_ssid.c_str());
}

// Retest de chaque minute : le réseau connu est-il revenu ?
void retest() {
    const bool seen = scan_networks();
    if (s_ssid.empty()) return;
    if (!seen) {
        Serial.printf("[net] Retest : « %s » absent (%u réseaux vus)\n", s_ssid.c_str(),
                      static_cast<unsigned>(s_visible.size()));
        return;
    }
    Serial.printf("[net] Retest : « %s » visible, connexion…\n", s_ssid.c_str());
    if (try_connect(s_ssid, s_pass) != WL_CONNECTED) {
        Serial.printf("[net] Retest : connexion à « %s » refusée\n", s_ssid.c_str());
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
        if (save_credentials(ssid, pass)) {
            Serial.printf("[net] Réseau « %s » enregistré : redémarrage\n", ssid.c_str());
            Serial.flush();
            delay(200);
            ESP.restart();
        }
        // Enregistrement impossible : le réseau sert jusqu'au prochain démarrage
        Serial.printf("[net] ERREUR : réseau « %s » non enregistré (NVS)\n", ssid.c_str());
        s_ssid = ssid;
        s_pass = pass;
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
        auto *fresh = new weather::CityWeather[weather::kMaxCities];
        const size_t n = weather::parse(body.c_str(), body.length(), fresh);
        if (n > 0) {
            xSemaphoreTake(s_weather_mutex, portMAX_DELAY);
            for (size_t i = 0; i < weather::city_count(); ++i) {
                if (fresh[i].valid) s_report.city[i] = fresh[i];
            }
            s_report.updated_utc = time(nullptr);
            ++s_report.version;
            xSemaphoreGive(s_weather_mutex);
            ok = true;
        }
        Serial.printf("[net] Météo : %u villes, %u octets\n", (unsigned)n, (unsigned)body.length());
        delete[] fresh;
    } else {
        ESP_LOGW(TAG, "Météo : HTTP %d (%s)", code, http.errorToString(code).c_str());
    }
    http.end();
    return ok;
}

// ---------- Tâche ----------

void net_task(void *) {
    load_credentials();

    // Pas d'écriture des identifiants en flash (NVS) par le pilote WiFi : pendant
    // une écriture flash le cache est coupé et l'interruption qui alimente l'écran attend.
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("ws-s3-lcd316");
    WiFi.setAutoReconnect(true);

    uint8_t mac[6];
    WiFi.macAddress(mac);
    ap_ssid(mac, s_ap_ssid, sizeof(s_ap_ssid));

    s_web.on("/", HTTP_GET, send_form);
    s_web.on("/save", HTTP_POST, handle_save);
    s_web.onNotFound(handle_other);

    uint32_t last_begin = millis();
    if (!s_ssid.empty()) {
        WiFi.begin(s_ssid.c_str(), s_pass.empty() ? nullptr : s_pass.c_str());
        ESP_LOGI(TAG, "Connexion à « %s »…", s_ssid.c_str());
    }

    bool ntp_started = false;
    bool time_synced = false;
    bool was_connected = false;
    uint32_t next_fetch = 0, last_rtc_sync = 0, last_status = 0;

    for (;;) {
        uint32_t now = millis();
        const bool forced = s_force_ap;
        if (forced) {
            s_force_ap = false;
            s_recovery.force_ap();
        }

        bool connected = WiFi.status() == WL_CONNECTED;
        switch (s_recovery.update(now, connected, !s_ssid.empty())) {
            case Recovery::Action::StartAp:
                if (forced) {
                    Serial.println("[net] Point d'accès sur demande (commande a)");
                } else if (!s_ssid.empty()) {
                    Serial.printf("[net] Pas de réseau « %s » depuis 5 min : point d'accès\n", s_ssid.c_str());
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
                Serial.printf("[net] WiFi connecté : IP %s, %d dBm\n", WiFi.localIP().toString().c_str(),
                              WiFi.RSSI());
            } else {
                Serial.println(s_recovery.ap_active() ? "[net] WiFi déconnecté (point d'accès ouvert)"
                                                      : "[net] WiFi perdu, reconnexion…");
                last_begin = now;
            }
        }
        if (now - last_status >= 500) {
            last_status = now;
            update_status();
        }

        // Réseau absent, point d'accès fermé : le pilote ne relance pas après certains
        // échecs (mot de passe refusé…), la tâche relance donc elle-même.
        if (!connected && !s_recovery.ap_active() && !s_ssid.empty() && now - last_begin >= kStaRetryMs) {
            last_begin = now;
            WiFi.disconnect();
            WiFi.begin(s_ssid.c_str(), s_pass.empty() ? nullptr : s_pass.c_str());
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

}  // namespace net
