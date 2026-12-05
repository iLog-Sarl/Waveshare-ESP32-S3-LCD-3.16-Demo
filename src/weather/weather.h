// Données météo : lieux suivis, codes WMO, analyse de la réponse Open-Meteo.
// Sans dépendance au matériel (testable sur PC).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace weather {

// Lieux suivis : les villes fixes de config/cities.json ("cities"), puis
// kRandomPlaces villes tirées au sort à chaque relevé dans le réservoir du même
// fichier ("random"). Le fichier est embarqué dans le firmware à la compilation et
// lu au démarrage (voir load_cities()).
struct City {
    char name[32] = "";
    char country[32] = "";
    float lat = 0;
    float lon = 0;
};

constexpr size_t kMaxCities = 8;     // villes fixes
constexpr size_t kMaxPool = 200;     // réservoir du tirage
constexpr size_t kRandomPlaces = 2;  // villes tirées au sort, après les villes fixes
constexpr size_t kMaxPlaces = kMaxCities + kRandomPlaces;  // points de l'écran, tableaux, URL
constexpr size_t kHourlyPoints = 24;

// Lit {"cities": [{"name", "country", "lat", "lon"}, …], "random": [même forme]}.
// Une ville sans nom ou aux coordonnées invalides est ignorée, comme une ville du
// réservoir qui est déjà une ville fixe ; au-delà de kMaxCities (kMaxPool pour le
// réservoir), le reste aussi. Retourne le nombre de villes fixes retenues. 0 : JSON
// invalide ou sans ville fixe, les listes en place sont gardées (au départ : Veyras
// seule, réservoir vide).
size_t load_cities(const char *json, size_t len);
size_t city_count();                  // villes fixes
const City &city(size_t index);       // ville fixe `index` (hors liste : la première)
size_t pool_size();                   // villes du réservoir
const City &pool_city(size_t index);  // ville du réservoir (hors réservoir : la première ville fixe)

size_t place_count();                 // villes fixes + villes tirées (moins de 2 si le réservoir est petit)
bool is_random(size_t place);         // vrai pour les villes tirées, en fin de liste

// Tire les villes au sort : r[k] (nombre de 32 bits, esp_random() sur la carte)
// choisit la k-ième parmi les villes du réservoir pas encore prises. La tâche réseau
// tire avant chaque build_url() ; parse() note le tirage dans chaque relevé.
void pick_random_places(const uint32_t r[kRandomPlaces]);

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
    int16_t pool = -1;       // ville tirée : index dans le réservoir (-1 : ville fixe)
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
