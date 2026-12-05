// Météo : liste des villes (JSON), points au hasard, codes WMO, points cardinaux,
// URL Open-Meteo, analyse JSON.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "weather/weather.h"

using namespace weather;

// Liste de référence, rechargée avant chaque test (setUp)
static const char kSixCities[] = R"({"cities": [
  {"name": "Sierre", "country": "Suisse", "lat": 46.2919, "lon": 7.5356},
  {"name": "Paris", "country": "France", "lat": 48.8566, "lon": 2.3522},
  {"name": "Londres", "country": "Royaume-Uni", "lat": 51.5072, "lon": -0.1276},
  {"name": "New York", "country": "États-Unis", "lat": 40.7128, "lon": -74.0060},
  {"name": "Pékin", "country": "Chine", "lat": 39.9042, "lon": 116.4074},
  {"name": "Téhéran", "country": "Iran", "lat": 35.6892, "lon": 51.3890}
]})";

void test_load_cities() {
    TEST_ASSERT_EQUAL(6, city_count());
    TEST_ASSERT_EQUAL_STRING("Sierre", city(0).name);
    TEST_ASSERT_EQUAL_STRING("États-Unis", city(3).country);
    TEST_ASSERT_EQUAL_FLOAT(116.4074f, city(4).lon);
    TEST_ASSERT_EQUAL_STRING("Sierre", city(99).name);  // hors liste : première ville
}

void test_load_cities_keeps_list_on_error() {
    const char bad[] = "{\"cities\": [";
    TEST_ASSERT_EQUAL(0, load_cities(bad, sizeof(bad) - 1));
    const char empty[] = "{\"cities\": []}";
    TEST_ASSERT_EQUAL(0, load_cities(empty, sizeof(empty) - 1));
    TEST_ASSERT_EQUAL(6, city_count());  // liste précédente gardée
}

void test_load_cities_skips_invalid_and_caps() {
    const char mixed[] = R"({"cities": [
      {"name": "", "lat": 1, "lon": 1},
      {"name": "Sans lat", "lon": 1},
      {"name": "Hors limites", "lat": 95, "lon": 1},
      {"name": "Ok", "lat": 10, "lon": 20}
    ]})";
    TEST_ASSERT_EQUAL(1, load_cities(mixed, sizeof(mixed) - 1));
    TEST_ASSERT_EQUAL_STRING("Ok", city(0).name);
    TEST_ASSERT_EQUAL_STRING("", city(0).country);  // pays facultatif

    // Nom trop long (17 « é » = 34 octets) : tronqué à 31 octets au plus, sans couper un « é »
    const char longname[] = R"({"cities": [{"name": "ééééééééééééééééé", "lat": 0, "lon": 0}]})";
    TEST_ASSERT_EQUAL(1, load_cities(longname, sizeof(longname) - 1));
    TEST_ASSERT_EQUAL(30, strlen(city(0).name));

    std::string many = "{\"cities\": [";
    for (int i = 0; i < 12; ++i) many += std::string(i ? "," : "") + "{\"name\": \"V\", \"lat\": 0, \"lon\": 0}";
    many += "]}";
    TEST_ASSERT_EQUAL(kMaxCities, load_cities(many.c_str(), many.size()));
}

// Le fichier livré (config/cities.json) doit rester lisible
void test_config_file_loads() {
    FILE *f = fopen("config/cities.json", "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, "config/cities.json introuvable (lancer depuis le dossier du projet)");
    char buf[4096];
    const size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    TEST_ASSERT_GREATER_THAN(0, load_cities(buf, n));
    char url[640];
    TEST_ASSERT_GREATER_THAN(0, build_url(url, sizeof(url)));
}

// Les points au hasard suivent les villes
void test_places_after_cities() {
    TEST_ASSERT_EQUAL(6 + kRandomPlaces, place_count());
    TEST_ASSERT_FALSE(is_random(5));
    TEST_ASSERT_TRUE(is_random(6));
    TEST_ASSERT_TRUE(is_random(7));
}

// Tirage uniforme sur la sphère : la moitié des points entre 30° S et 30° N
void test_random_point() {
    float lat, lon;
    random_point(0, 0, lat, lon);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -90.0f, lat);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -180.0f, lon);
    random_point(0x40000000u, 0x80000000u, lat, lon);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -30.0f, lat);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, lon);
    random_point(0x80000000u, 0xC0000000u, lat, lon);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, lat);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f, lon);
    random_point(0xC0000000u, 0xFFFFFFFFu, lat, lon);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 30.0f, lat);
    TEST_ASSERT_TRUE(lon < 180.0f);
    random_point(0xFFFFFFFFu, 0, lat, lon);
    TEST_ASSERT_TRUE(lat > 89.9f && lat <= 90.0f);
}

void test_coords_name() {
    char buf[32];
    TEST_ASSERT_EQUAL_STRING("23° S · 151° O", coords_name(-23.4f, -151.2f, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("46° N · 8° E", coords_name(46.3f, 7.54f, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("0° N · 180° E", coords_name(0.0f, 179.6f, buf, sizeof(buf)));
}

void test_describe_known_and_unknown_codes() {
    TEST_ASSERT_EQUAL_STRING("Ciel dégagé", describe(0).text);
    TEST_ASSERT_EQUAL(Icon::Clear, describe(0).icon);
    TEST_ASSERT_EQUAL(Icon::PartlyCloudy, describe(2).icon);
    TEST_ASSERT_EQUAL(Icon::Fog, describe(45).icon);
    TEST_ASSERT_EQUAL(Icon::Rain, describe(81).icon);
    TEST_ASSERT_EQUAL(Icon::Snow, describe(75).icon);
    TEST_ASSERT_EQUAL(Icon::Thunder, describe(99).icon);
    TEST_ASSERT_EQUAL_STRING("Inconnu", describe(42).text);
}

void test_cardinal() {
    TEST_ASSERT_EQUAL_STRING("N", cardinal(0));
    TEST_ASSERT_EQUAL_STRING("N", cardinal(350));
    TEST_ASSERT_EQUAL_STRING("NE", cardinal(40));
    TEST_ASSERT_EQUAL_STRING("E", cardinal(90));
    TEST_ASSERT_EQUAL_STRING("SO", cardinal(225));
    TEST_ASSERT_EQUAL_STRING("O", cardinal(-90));
}

void test_url_has_all_places() {
    set_random_place(0, -23.4f, -151.2f);
    set_random_place(1, 5.0f, -30.0f);
    char url[640];
    const size_t n = build_url(url, sizeof(url));
    TEST_ASSERT_GREATER_THAN(0, n);
    TEST_ASSERT_NOT_NULL(strstr(url, "latitude=46.2919,48.8566,51.5072,40.7128,39.9042,35.6892,-23.4000,5.0000&"));
    TEST_ASSERT_NOT_NULL(strstr(url, "longitude=7.5356,2.3522,-0.1276,-74.0060,116.4074,51.3890,-151.2000,-30.0000&"));
    TEST_ASSERT_NOT_NULL(strstr(url, "forecast_hours=24"));
    TEST_ASSERT_EQUAL(0, build_url(url, 64));  // tampon trop court : refus

    // Liste pleine, coordonnées les plus longues : l'URL tient dans le tampon du firmware
    std::string many = "{\"cities\": [";
    for (size_t i = 0; i < kMaxCities; ++i)
        many += std::string(i ? "," : "") + "{\"name\": \"V\", \"lat\": -89.9999, \"lon\": -179.9999}";
    many += "]}";
    TEST_ASSERT_EQUAL(kMaxCities, load_cities(many.c_str(), many.size()));
    set_random_place(0, -89.9999f, -179.9999f);
    set_random_place(1, -89.9999f, -179.9999f);
    TEST_ASSERT_GREATER_THAN(0, build_url(url, sizeof(url)));
}

// Forme de la réponse Open-Meteo pour plusieurs lieux (tableau d'objets)
static const char kTwoCities[] = R"([
  {"latitude":46.3,"longitude":7.54,"elevation":651.0,"utc_offset_seconds":3600,"timezone":"Europe/Zurich",
   "current":{"time":"2026-12-04T21:00","temperature_2m":-1.4,"relative_humidity_2m":81,
              "apparent_temperature":-4.9,"is_day":0,"weather_code":71,"wind_speed_10m":7.6,
              "wind_direction_10m":252,"pressure_msl":1021.3},
   "hourly":{"time":["2026-12-04T21:00","2026-12-04T22:00"],"temperature_2m":[-1.4,-2.0]},
   "daily":{"time":["2026-12-04","2026-12-05"],"temperature_2m_max":[3.1,2.0],"temperature_2m_min":[-3.2,-4.0]}},
  {"latitude":48.86,"longitude":2.35,"utc_offset_seconds":3600,
   "current":{"temperature_2m":6.0,"relative_humidity_2m":90,"apparent_temperature":3.5,"is_day":0,
              "weather_code":3,"wind_speed_10m":12.0,"wind_direction_10m":200,"pressure_msl":1015.0},
   "hourly":{"temperature_2m":[6.0,5.8,5.5]},
   "daily":{"temperature_2m_max":[8.0],"temperature_2m_min":[4.0]}}
])";

void test_parse_two_cities() {
    CityWeather out[kMaxPlaces];
    TEST_ASSERT_EQUAL(2, parse(kTwoCities, sizeof(kTwoCities) - 1, out));

    TEST_ASSERT_TRUE(out[0].valid);
    TEST_ASSERT_EQUAL_FLOAT(-1.4f, out[0].temp);
    TEST_ASSERT_EQUAL_FLOAT(-4.9f, out[0].feels_like);
    TEST_ASSERT_EQUAL(71, out[0].code);
    TEST_ASSERT_FALSE(out[0].is_day);
    TEST_ASSERT_EQUAL(3600, out[0].utc_offset_s);
    TEST_ASSERT_EQUAL_FLOAT(46.3f, out[0].lat);
    TEST_ASSERT_EQUAL_FLOAT(7.54f, out[0].lon);
    TEST_ASSERT_EQUAL_FLOAT(651.0f, out[0].elevation);
    TEST_ASSERT_EQUAL_FLOAT(3.1f, out[0].temp_max);
    TEST_ASSERT_EQUAL_FLOAT(-3.2f, out[0].temp_min);
    TEST_ASSERT_EQUAL(2, out[0].hourly_count);
    TEST_ASSERT_EQUAL_FLOAT(-2.0f, out[0].hourly[1]);

    TEST_ASSERT_TRUE(out[1].valid);
    TEST_ASSERT_EQUAL_FLOAT(1015.0f, out[1].pressure);
    TEST_ASSERT_EQUAL(3, out[1].hourly_count);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, out[1].elevation);  // absente : 0
    TEST_ASSERT_FALSE(out[2].valid);  // ville absente de la réponse
}

void test_parse_rejects_garbage() {
    CityWeather out[kMaxPlaces];
    const char bad[] = "{\"error\":true,\"reason\":\"Parameter";
    TEST_ASSERT_EQUAL(0, parse(bad, sizeof(bad) - 1, out));
    const char err[] = "{\"error\":true,\"reason\":\"Invalid\"}";  // objet d'erreur, pas de « current »
    TEST_ASSERT_EQUAL(0, parse(err, sizeof(err) - 1, out));
}

void setUp() { load_cities(kSixCities, sizeof(kSixCities) - 1); }
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_load_cities);
    RUN_TEST(test_load_cities_keeps_list_on_error);
    RUN_TEST(test_load_cities_skips_invalid_and_caps);
    RUN_TEST(test_config_file_loads);
    RUN_TEST(test_places_after_cities);
    RUN_TEST(test_random_point);
    RUN_TEST(test_coords_name);
    RUN_TEST(test_describe_known_and_unknown_codes);
    RUN_TEST(test_cardinal);
    RUN_TEST(test_url_has_all_places);
    RUN_TEST(test_parse_two_cities);
    RUN_TEST(test_parse_rejects_garbage);
    return UNITY_END();
}
