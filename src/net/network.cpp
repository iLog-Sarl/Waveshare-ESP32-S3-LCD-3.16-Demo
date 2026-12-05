#include "network.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_log.h>
#include <esp_sntp.h>
#include <freertos/semphr.h>

#include "sensors/sensors.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "include/secrets.h absent : copier include/secrets.example.h (mode hors ligne)"
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif
#ifndef LOCAL_TZ
#define LOCAL_TZ "CET-1CEST,M3.5.0,M10.5.0/3"
#endif

namespace net {
namespace {

constexpr const char *TAG = "net";
constexpr uint32_t kRefreshOkMs = 10 * 60 * 1000;   // relevé toutes les 10 min
constexpr uint32_t kRetryMs = 30 * 1000;            // nouvel essai après un échec
constexpr uint32_t kRtcResyncMs = 6 * 3600 * 1000;  // remise à l'heure du PCF85063

portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;
Status s_status;
SemaphoreHandle_t s_weather_mutex = nullptr;
weather::Report s_report;
volatile bool s_refresh_request = false;
volatile bool s_ntp_event = false;

void on_ntp_sync(struct timeval *) { s_ntp_event = true; }

void update_status() {
    Status st;
    {
        portENTER_CRITICAL(&s_status_lock);
        st = s_status;
        portEXIT_CRITICAL(&s_status_lock);
    }
    const bool connected = WiFi.status() == WL_CONNECTED;
    st.state = connected ? State::Connected : State::Connecting;
    st.rssi = connected ? WiFi.RSSI() : 0;
    strlcpy(st.ssid, WIFI_SSID, sizeof(st.ssid));
    strlcpy(st.ip, connected ? WiFi.localIP().toString().c_str() : "-", sizeof(st.ip));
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

void net_task(void *) {
    // Pas d'écriture des identifiants en flash (NVS) : pendant une écriture flash
    // le cache est coupé et l'interruption qui alimente l'écran attend.
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("ws-s3-lcd316");
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    ESP_LOGI(TAG, "Connexion à « %s »…", WIFI_SSID);

    bool ntp_started = false;
    bool time_synced = false;
    bool was_connected = false;
    uint32_t next_fetch = 0, last_rtc_sync = 0;

    for (;;) {
        update_status();
        const uint32_t now = millis();

        const bool connected = WiFi.status() == WL_CONNECTED;
        if (connected != was_connected) {
            was_connected = connected;
            if (connected) {
                Serial.printf("[net] WiFi connecté : IP %s, %d dBm\n", WiFi.localIP().toString().c_str(),
                              WiFi.RSSI());
            } else {
                Serial.println("[net] WiFi perdu, reconnexion…");
            }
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
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

}  // namespace

void start() {
    // Fuseau local, aussi utile hors ligne (heure reprise du PCF85063)
    setenv("TZ", LOCAL_TZ, 1);
    tzset();
    s_weather_mutex = xSemaphoreCreateMutex();

    if (strlen(WIFI_SSID) == 0) {
        s_status.state = State::NoCredentials;
        ESP_LOGW(TAG, "Pas d'identifiants WiFi : mode hors ligne");
        return;
    }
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

}  // namespace net
