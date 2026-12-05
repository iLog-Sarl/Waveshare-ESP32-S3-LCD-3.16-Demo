// WiFi, heure NTP et relevés météo Open-Meteo, dans une tâche dédiée (cœur 0)
// pour que les attentes réseau ne figent jamais l'affichage.
//
// Réseau connu : celui saisi sur la page du point d'accès (gardé en NVS), sinon
// celui de include/secrets.h. Sans lui pendant 5 min, la carte ouvre un point
// d'accès (voir wifi_recovery.h) avec une page de réglage sur http://192.168.4.1.
#pragma once

#include <stdint.h>

#include "weather/weather.h"

namespace net {

enum class State : uint8_t {
    Connecting,   // en attente du réseau connu
    Connected,
    AccessPoint,  // point d'accès ouvert (réseau connu absent ou aucun réseau connu)
};

struct Status {
    State state = State::Connecting;
    int8_t rssi = 0;
    char ssid[33] = "";     // réseau connu ("" : aucun)
    char ap_ssid[33] = "";  // nom du point d'accès
    char ip[16] = "";       // adresse sur le réseau connu, ou celle du point d'accès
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

// Ouvre le point d'accès tout de suite, même connecté (commande série a, pour essai :
// si le réseau connu est là, le retest de la minute suivante le retrouve)
void force_access_point();

}  // namespace net
