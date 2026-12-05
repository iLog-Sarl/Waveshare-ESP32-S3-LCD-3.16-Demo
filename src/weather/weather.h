// Données météo : villes suivies, codes WMO, analyse de la réponse Open-Meteo.
// Sans dépendance au matériel (testable sur PC).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace weather {

// Lieux suivis : les villes de config/cities.json, embarqué dans le firmware à la
// compilation et lu au démarrage (voir load_cities()), puis kRandomPlaces points
// tirés au hasard sur le globe, en fin de liste, renouvelés à chaque relevé (voir
// set_random_place()).
struct City {
    char name[32] = "";
    char country[32] = "";
    float lat = 0;
    float lon = 0;
};

constexpr size_t kMaxCities = 8;     // villes de config/cities.json
constexpr size_t kRandomPlaces = 2;  // points au hasard, après les villes
constexpr size_t kMaxPlaces = kMaxCities + kRandomPlaces;  // points de l'écran, tableaux, URL
constexpr size_t kHourlyPoints = 24;

// Lit {"cities": [{"name", "country", "lat", "lon"}, …]}. Une ville sans nom ou
// aux coordonnées invalides est ignorée ; au-delà de kMaxCities, le reste aussi.
// Retourne le nombre de villes retenues. 0 : JSON invalide ou sans ville, la liste
// en place est gardée (au départ : Veyras seule).
size_t load_cities(const char *json, size_t len);
size_t city_count();             // villes seulement
const City &city(size_t index);  // ville `index` (hors liste : la première)

size_t place_count();            // villes + points au hasard
bool is_random(size_t place);    // vrai pour les kRandomPlaces derniers lieux

// Point tiré uniformément sur la sphère à partir de deux nombres de 32 bits : chaque
// km² a la même chance (une latitude uniforme surchargerait les pôles).
void random_point(uint32_t r1, uint32_t r2, float &lat, float &lon);
// Fixe le point au hasard k (0 … kRandomPlaces - 1) ; la tâche réseau le tire avant
// chaque build_url().
void set_random_place(size_t k, float lat, float lon);
// Nom d'un point : « 23° S · 151° O » (degrés entiers : tient en 36 px à côté de la
// colonne de droite du tableau). Retourne `out`.
const char *coords_name(float lat, float lon, char *out, size_t size);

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
    float lat = 0;           // point de grille retenu par Open-Meteo
    float lon = 0;
    float elevation = 0;     // m (0 en mer)
    float hourly[kHourlyPoints] = {};  // température des 24 prochaines heures
    size_t hourly_count = 0;
};

struct Report {
    CityWeather city[kMaxPlaces];
    uint32_t version = 0;       // incrémenté à chaque mise à jour réussie
    int64_t updated_utc = 0;    // heure de la dernière mise à jour
};

// URL de la requête groupée (tous les lieux en un appel)
// Écrit dans `buf` ; retourne la longueur ou 0 si trop court.
size_t build_url(char *buf, size_t size);

// Analyse la réponse JSON (tableau d'un objet par lieu, dans l'ordre de la liste).
// Retourne le nombre de lieux lus.
size_t parse(const char *json, size_t len, CityWeather out[kMaxPlaces]);

// Point cardinal (N, NE, E…) pour une direction en degrés
const char *cardinal(float degrees);

}  // namespace weather
