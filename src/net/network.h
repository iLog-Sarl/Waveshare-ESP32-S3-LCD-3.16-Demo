// WiFi, heure NTP et relevés météo Open-Meteo, dans une tâche dédiée (cœur 0)
// pour que les attentes réseau ne figent jamais l'affichage.
#pragma once

#include <stdint.h>

#include "weather/weather.h"

namespace net {

enum class State : uint8_t { NoCredentials, Connecting, Connected, Offline };

struct Status {
    State state = State::Connecting;
    int8_t rssi = 0;
    char ssid[33] = "";
    char ip[16] = "";
    char mac[18] = "";
    bool time_synced = false;
    uint32_t weather_ok = 0;     // relevés réussis
    uint32_t weather_fail = 0;   // relevés échoués
};

void start();

Status status();

// Copie du dernier relevé météo (sous verrou, sans attente réseau)
void weather_snapshot(weather::Report &out);
uint32_t weather_version();

// Demande un relevé immédiat
void refresh_weather();

}  // namespace net
