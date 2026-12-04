// Météo : codes WMO, points cardinaux, URL Open-Meteo, analyse JSON.
#include <string.h>
#include <unity.h>

#include "weather/weather.h"

using namespace weather;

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

void test_url_has_all_cities() {
    char url[640];
    const size_t n = build_url(url, sizeof(url));
    TEST_ASSERT_GREATER_THAN(0, n);
    TEST_ASSERT_NOT_NULL(strstr(url, "latitude=46.2919,48.8566,51.5072,40.7128,39.9042,35.6892&"));
    TEST_ASSERT_NOT_NULL(strstr(url, "longitude=7.5356,2.3522,-0.1276,-74.0060,116.4074,51.3890&"));
    TEST_ASSERT_NOT_NULL(strstr(url, "forecast_hours=24"));
    TEST_ASSERT_EQUAL(0, build_url(url, 64));  // tampon trop court : refus
}

// Forme de la réponse Open-Meteo pour plusieurs lieux (tableau d'objets)
static const char kTwoCities[] = R"([
  {"latitude":46.3,"longitude":7.54,"utc_offset_seconds":3600,"timezone":"Europe/Zurich",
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
    CityWeather out[kCityCount];
    TEST_ASSERT_EQUAL(2, parse(kTwoCities, sizeof(kTwoCities) - 1, out));

    TEST_ASSERT_TRUE(out[0].valid);
    TEST_ASSERT_EQUAL_FLOAT(-1.4f, out[0].temp);
    TEST_ASSERT_EQUAL_FLOAT(-4.9f, out[0].feels_like);
    TEST_ASSERT_EQUAL(71, out[0].code);
    TEST_ASSERT_FALSE(out[0].is_day);
    TEST_ASSERT_EQUAL(3600, out[0].utc_offset_s);
    TEST_ASSERT_EQUAL_FLOAT(3.1f, out[0].temp_max);
    TEST_ASSERT_EQUAL_FLOAT(-3.2f, out[0].temp_min);
    TEST_ASSERT_EQUAL(2, out[0].hourly_count);
    TEST_ASSERT_EQUAL_FLOAT(-2.0f, out[0].hourly[1]);

    TEST_ASSERT_TRUE(out[1].valid);
    TEST_ASSERT_EQUAL_FLOAT(1015.0f, out[1].pressure);
    TEST_ASSERT_EQUAL(3, out[1].hourly_count);
    TEST_ASSERT_FALSE(out[2].valid);  // ville absente de la réponse
}

void test_parse_rejects_garbage() {
    CityWeather out[kCityCount];
    const char bad[] = "{\"error\":true,\"reason\":\"Parameter";
    TEST_ASSERT_EQUAL(0, parse(bad, sizeof(bad) - 1, out));
    const char err[] = "{\"error\":true,\"reason\":\"Invalid\"}";  // objet d'erreur, pas de « current »
    TEST_ASSERT_EQUAL(0, parse(err, sizeof(err) - 1, out));
}

void setUp() {}
void tearDown() {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_describe_known_and_unknown_codes);
    RUN_TEST(test_cardinal);
    RUN_TEST(test_url_has_all_cities);
    RUN_TEST(test_parse_two_cities);
    RUN_TEST(test_parse_rejects_garbage);
    return UNITY_END();
}
