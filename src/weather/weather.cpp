#include "weather.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace weather {

Condition describe(int code) {
    switch (code) {
        case 0: return {"Ciel dégagé", Icon::Clear};
        case 1: return {"Plutôt dégagé", Icon::PartlyCloudy};
        case 2: return {"Partiellement nuageux", Icon::PartlyCloudy};
        case 3: return {"Couvert", Icon::Cloudy};
        case 45: return {"Brouillard", Icon::Fog};
        case 48: return {"Brouillard givrant", Icon::Fog};
        case 51: return {"Bruine légère", Icon::Drizzle};
        case 53: return {"Bruine", Icon::Drizzle};
        case 55: return {"Bruine dense", Icon::Drizzle};
        case 56:
        case 57: return {"Bruine verglaçante", Icon::Drizzle};
        case 61: return {"Pluie faible", Icon::Rain};
        case 63: return {"Pluie", Icon::Rain};
        case 65: return {"Pluie forte", Icon::Rain};
        case 66:
        case 67: return {"Pluie verglaçante", Icon::Rain};
        case 71: return {"Neige faible", Icon::Snow};
        case 73: return {"Neige", Icon::Snow};
        case 75: return {"Neige forte", Icon::Snow};
        case 77: return {"Grains de neige", Icon::Snow};
        case 80: return {"Averses légères", Icon::Rain};
        case 81: return {"Averses", Icon::Rain};
        case 82: return {"Averses violentes", Icon::Rain};
        case 85:
        case 86: return {"Averses de neige", Icon::Snow};
        case 95: return {"Orage", Icon::Thunder};
        case 96:
        case 99: return {"Orage de grêle", Icon::Thunder};
        default: return {"Inconnu", Icon::Cloudy};
    }
}

namespace {

City s_cities[kMaxCities] = {[] {
    City c;  // liste de départ, si config/cities.json n'est pas lisible
    strcpy(c.name, "Veyras");
    strcpy(c.country, "Suisse");
    c.lat = 46.3021f;
    c.lon = 7.5362f;
    return c;
}()};
size_t s_city_count = 1;
std::vector<City> s_pool;           // réservoir du tirage (fixé au démarrage)
size_t s_pick[kRandomPlaces] = {};  // villes tirées : index dans s_pool

size_t random_count() { return std::min(kRandomPlaces, s_pool.size()); }

const City &place(size_t i) { return i < s_city_count ? s_cities[i] : s_pool[s_pick[i - s_city_count]]; }

// Copie tronquée à size - 1 octets, sans couper un caractère UTF-8 en deux
void copy_text(char *dst, size_t size, const char *src) {
    snprintf(dst, size, "%s", src ? src : "");
    size_t n = strlen(dst);
    if (src && src[n] != '\0') {
        while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) --n;
        dst[n] = '\0';
    }
}

// Lit une ville ; faux si elle est à ignorer (sans nom, coordonnées invalides)
bool read_city(JsonObjectConst c, City &out) {
    const char *name = c["name"];
    if (!name || !*name || !c["lat"].is<float>() || !c["lon"].is<float>()) return false;
    const float lat = c["lat"], lon = c["lon"];
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180) return false;
    copy_text(out.name, sizeof(out.name), name);
    copy_text(out.country, sizeof(out.country), c["country"]);
    out.lat = lat;
    out.lon = lon;
    return true;
}

}  // namespace

size_t load_cities(const char *json, size_t len) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) return 0;
    City loaded[kMaxCities];
    size_t n = 0;
    for (JsonObjectConst c : doc["cities"].as<JsonArrayConst>()) {
        if (n >= kMaxCities) break;
        if (read_city(c, loaded[n])) ++n;
    }
    if (n == 0) return 0;

    std::vector<City> pool;
    for (JsonObjectConst c : doc["random"].as<JsonArrayConst>()) {
        if (pool.size() >= kMaxPool) break;
        City p;
        if (!read_city(c, p)) continue;
        const bool fixed = std::any_of(loaded, loaded + n, [&](const City &f) { return strcmp(f.name, p.name) == 0; });
        if (!fixed) pool.push_back(p);
    }

    for (size_t i = 0; i < n; ++i) s_cities[i] = loaded[i];
    s_city_count = n;
    s_pool = std::move(pool);
    for (size_t k = 0; k < kRandomPlaces; ++k) s_pick[k] = k;  // avant le premier tirage
    return n;
}

size_t city_count() { return s_city_count; }

const City &city(size_t index) { return s_cities[index < s_city_count ? index : 0]; }

size_t pool_size() { return s_pool.size(); }

const City &pool_city(size_t index) { return index < s_pool.size() ? s_pool[index] : s_cities[0]; }

size_t place_count() { return s_city_count + random_count(); }

bool is_random(size_t place) { return place >= s_city_count; }

void pick_random_places(const uint32_t r[kRandomPlaces]) {
    const size_t n = s_pool.size();
    size_t taken[kRandomPlaces];
    for (size_t k = 0; k < random_count(); ++k) {
        size_t idx = r[k] % (n - k);  // rang parmi les villes pas encore prises
        std::sort(taken, taken + k);
        for (size_t j = 0; j < k; ++j) {
            if (idx >= taken[j]) ++idx;
        }
        taken[k] = idx;
        s_pick[k] = idx;
    }
}

size_t build_url(char *buf, size_t size) {
    char lat[128] = "", lon[128] = "";  // 10 lieux × 10 caractères au plus
    size_t pl = 0, po = 0;
    for (size_t i = 0; i < place_count(); ++i) {
        pl += snprintf(lat + pl, sizeof(lat) - pl, "%s%.4f", i ? "," : "", place(i).lat);
        po += snprintf(lon + po, sizeof(lon) - po, "%s%.4f", i ? "," : "", place(i).lon);
        if (pl >= sizeof(lat) || po >= sizeof(lon)) return 0;
    }
    const int n = snprintf(buf, size,
        "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
        "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,"
        "weather_code,wind_speed_10m,wind_direction_10m,pressure_msl"
        "&hourly=temperature_2m&forecast_hours=%u"
        "&daily=temperature_2m_max,temperature_2m_min&forecast_days=2"
        "&timezone=auto",
        lat, lon, static_cast<unsigned>(kHourlyPoints));
    return (n > 0 && static_cast<size_t>(n) < size) ? static_cast<size_t>(n) : 0;
}

namespace {

bool parse_one(JsonObjectConst o, CityWeather &w) {
    JsonObjectConst cur = o["current"];
    if (cur.isNull()) return false;
    w.temp = cur["temperature_2m"] | NAN;
    w.feels_like = cur["apparent_temperature"] | NAN;
    w.humidity = cur["relative_humidity_2m"] | NAN;
    w.wind_kmh = cur["wind_speed_10m"] | NAN;
    w.wind_dir = cur["wind_direction_10m"] | 0.0f;
    w.pressure = cur["pressure_msl"] | NAN;
    w.code = cur["weather_code"] | 0;
    w.is_day = (cur["is_day"] | 1) != 0;
    w.utc_offset_s = o["utc_offset_seconds"] | 0;

    JsonArrayConst tmax = o["daily"]["temperature_2m_max"];
    JsonArrayConst tmin = o["daily"]["temperature_2m_min"];
    w.temp_max = tmax.size() ? tmax[0].as<float>() : w.temp;
    w.temp_min = tmin.size() ? tmin[0].as<float>() : w.temp;

    JsonArrayConst hourly = o["hourly"]["temperature_2m"];
    w.hourly_count = 0;
    for (JsonVariantConst v : hourly) {
        if (w.hourly_count >= kHourlyPoints) break;
        w.hourly[w.hourly_count++] = v.as<float>();
    }
    w.valid = !isnan(w.temp);
    return w.valid;
}

}  // namespace

size_t parse(const char *json, size_t len, CityWeather out[kMaxPlaces]) {
    // Filtre : on ne garde que les champs utiles (économise la mémoire)
    JsonDocument filter;
    JsonObject f = filter[0].to<JsonObject>();
    f["utc_offset_seconds"] = true;
    f["current"] = true;
    f["hourly"]["temperature_2m"] = true;
    f["daily"]["temperature_2m_max"] = true;
    f["daily"]["temperature_2m_min"] = true;

    JsonDocument doc;
    const DeserializationError err =
        deserializeJson(doc, json, len, DeserializationOption::Filter(filter));
    if (err) return 0;

    size_t count = 0;
    if (doc.is<JsonArrayConst>()) {
        JsonArrayConst arr = doc.as<JsonArrayConst>();
        for (size_t i = 0; i < place_count() && i < arr.size(); ++i) {
            out[i].pool = is_random(i) ? static_cast<int16_t>(s_pick[i - s_city_count]) : -1;
            if (parse_one(arr[i], out[i])) ++count;
        }
    } else if (doc.is<JsonObjectConst>()) {  // un seul lieu : objet au lieu d'un tableau
        out[0].pool = -1;
        if (parse_one(doc.as<JsonObjectConst>(), out[0])) ++count;
    }
    return count;
}

const char *cardinal(float degrees) {
    static const char *const kNames[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    float d = fmodf(degrees, 360.0f);
    if (d < 0) d += 360.0f;
    return kNames[static_cast<int>((d + 22.5f) / 45.0f) % 8];
}

}  // namespace weather
