// Données météo : villes suivies, codes WMO, analyse de la réponse Open-Meteo.
// Sans dépendance au matériel (testable sur PC).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace weather {

// Villes suivies : lues au démarrage dans config/cities.json, embarqué dans le
// firmware à la compilation (voir load_cities()).
struct City {
    char name[32] = "";
    char country[32] = "";
    float lat = 0;
    float lon = 0;
};

constexpr size_t kMaxCities = 8;  // points de l'écran, tableaux, longueur de l'URL
constexpr size_t kHourlyPoints = 24;

// Lit {"cities": [{"name", "country", "lat", "lon"}, …]}. Une ville sans nom ou
// aux coordonnées invalides est ignorée ; au-delà de kMaxCities, le reste aussi.
// Retourne le nombre de villes retenues. 0 : JSON invalide ou sans ville, la liste
// en place est gardée (au départ : Sierre seule).
size_t load_cities(const char *json, size_t len);
size_t city_count();
const City &city(size_t index);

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
    CityWeather city[kMaxCities];
    uint32_t version = 0;       // incrémenté à chaque mise à jour réussie
    int64_t updated_utc = 0;    // heure de la dernière mise à jour
};

// URL de la requête groupée (toutes les villes en un appel)
// Écrit dans `buf` ; retourne la longueur ou 0 si trop court.
size_t build_url(char *buf, size_t size);

// Analyse la réponse JSON (tableau d'un objet par ville, dans l'ordre de la liste).
// Retourne le nombre de villes lues.
size_t parse(const char *json, size_t len, CityWeather out[kMaxCities]);

// Point cardinal (N, NE, E…) pour une direction en degrés
const char *cardinal(float degrees);

}  // namespace weather
