// Données météo : villes suivies, codes WMO, analyse de la réponse Open-Meteo.
// Sans dépendance au matériel (testable sur PC).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace weather {

struct City {
    const char *name;
    const char *country;
    float lat;
    float lon;
};

constexpr City kCities[] = {
    {"Sierre", "Suisse", 46.2919f, 7.5356f},
    {"Paris", "France", 48.8566f, 2.3522f},
    {"Londres", "Royaume-Uni", 51.5072f, -0.1276f},
    {"New York", "États-Unis", 40.7128f, -74.0060f},
    {"Pékin", "Chine", 39.9042f, 116.4074f},
    {"Téhéran", "Iran", 35.6892f, 51.3890f},
};
constexpr size_t kCityCount = sizeof(kCities) / sizeof(kCities[0]);
constexpr size_t kHourlyPoints = 24;

enum class Icon : uint8_t { Clear, PartlyCloudy, Cloudy, Fog, Drizzle, Rain, Snow, Thunder };

struct Condition {
    const char *text;  // en français
    Icon icon;
};

// Code météo WMO (champ weather_code d'Open-Meteo) → libellé + pictogramme
Condition describe(int wmo_code);

struct CityWeather {
    bool valid = false;
    float temp = 0;          // °C
    float feels_like = 0;    // °C
    float humidity = 0;      // %
    float wind_kmh = 0;
    float wind_dir = 0;      // degrés, direction d'où vient le vent
    float pressure = 0;      // hPa, niveau de la mer
    float temp_min = 0;      // jour en cours
    float temp_max = 0;
    int code = 0;            // WMO
    bool is_day = true;
    int32_t utc_offset_s = 0;
    float hourly[kHourlyPoints] = {};  // température des 24 prochaines heures
    size_t hourly_count = 0;
};

struct Report {
    CityWeather city[kCityCount];
    uint32_t version = 0;       // incrémenté à chaque mise à jour réussie
    int64_t updated_utc = 0;    // heure de la dernière mise à jour
};

// URL de la requête groupée (toutes les villes en un appel)
// Écrit dans `buf` ; retourne la longueur ou 0 si trop court.
size_t build_url(char *buf, size_t size);

// Analyse la réponse JSON (tableau d'un objet par ville, dans l'ordre de kCities).
// Retourne le nombre de villes lues.
size_t parse(const char *json, size_t len, CityWeather out[kCityCount]);

// Point cardinal (N, NE, E…) pour une direction en degrés
const char *cardinal(float degrees);

}  // namespace weather
