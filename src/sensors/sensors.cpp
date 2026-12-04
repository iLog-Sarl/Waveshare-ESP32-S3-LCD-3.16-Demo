#include "sensors.h"

#include <Arduino.h>
#include <SensorPCF85063.hpp>
#include <SensorQMI8658.hpp>
#include <Wire.h>
#include <esp_log.h>
#include <sys/time.h>

#include <ws316_board.h>

namespace sensors {
namespace {

constexpr const char *TAG = "sensors";
constexpr uint32_t kImuPeriodMs = 10;      // 100 Hz
constexpr float kFilterAlpha = 0.25f;      // lissage exponentiel pour l'affichage
constexpr int kCalibrationSamples = 100;

SensorQMI8658 s_imu;
SensorPCF85063 s_rtc;
bool s_imu_ok = false;

portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
Motion s_motion;
Clock s_clock;
volatile bool s_calibrate_request = false;
volatile bool s_rtc_write_request = false;
volatile time_t s_rtc_write_value = 0;

bool init_imu() {
    // Bus déjà ouvert par sensor_task : broches -1 pour que SensorLib ne les reconfigure pas
    if (!s_imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS, -1, -1)) {
        ESP_LOGE(TAG, "QMI8658 absent");
        return false;
    }
    ESP_LOGI(TAG, "QMI8658 id 0x%02X", s_imu.getChipID());
    s_imu.configAccelerometer(SensorQMI8658::ACC_RANGE_4G, SensorQMI8658::ACC_ODR_250Hz,
                              SensorQMI8658::LPF_MODE_0);
    s_imu.configGyroscope(SensorQMI8658::GYR_RANGE_512DPS, SensorQMI8658::GYR_ODR_224_2Hz,
                          SensorQMI8658::LPF_MODE_3);
    s_imu.enableAccelerometer();
    s_imu.enableGyroscope();
    return true;
}

void rtc_to_system_time() {
    if (!s_rtc.begin(Wire, -1, -1)) {
        ESP_LOGW(TAG, "PCF85063 absent");
        return;
    }
    const bool integrity = s_rtc.isClockIntegrityGuaranteed();
    const RTC_DateTime dt = s_rtc.getDateTime();
    struct tm t = {};
    t.tm_year = dt.getYear() - 1900;
    t.tm_mon = dt.getMonth() - 1;
    t.tm_mday = dt.getDay();
    t.tm_hour = dt.getHour();
    t.tm_min = dt.getMinute();
    t.tm_sec = dt.getSecond();
    const time_t utc = utc_from_tm(t);

    portENTER_CRITICAL(&s_lock);
    s_clock.present = true;
    s_clock.valid = integrity && dt.getYear() >= 2025;
    s_clock.utc = utc;
    portEXIT_CRITICAL(&s_lock);

    // Heure système depuis l'horloge, en attendant le NTP
    if (s_clock.valid && time(nullptr) < 1700000000) {
        timeval tv = {utc, 0};
        settimeofday(&tv, nullptr);
        ESP_LOGI(TAG, "Heure système reprise du PCF85063");
    }
}

void read_rtc() {
    const RTC_DateTime dt = s_rtc.getDateTime();
    struct tm t = {};
    t.tm_year = dt.getYear() - 1900;
    t.tm_mon = dt.getMonth() - 1;
    t.tm_mday = dt.getDay();
    t.tm_hour = dt.getHour();
    t.tm_min = dt.getMinute();
    t.tm_sec = dt.getSecond();
    const time_t utc = utc_from_tm(t);
    portENTER_CRITICAL(&s_lock);
    s_clock.utc = utc;
    portEXIT_CRITICAL(&s_lock);
}

void write_rtc(time_t utc) {
    struct tm t;
    gmtime_r(&utc, &t);
    s_rtc.setDateTime(RTC_DateTime(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec));
    portENTER_CRITICAL(&s_lock);
    s_clock.valid = true;
    s_clock.utc = utc;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "PCF85063 mis à l'heure (UTC)");
}

void sensor_task(void *) {
    Wire.begin(ws316::board::kI2cSda, ws316::board::kI2cScl, 400000);
    s_imu_ok = init_imu();
    rtc_to_system_time();

    float bias[3] = {0, 0, 0};
    float acc[3] = {0, 0, 0}, gyr[3] = {0, 0, 0};
    bool first = true;
    int calib_count = -1;
    float calib_sum[3] = {0, 0, 0};
    uint32_t samples = 0, rate_t0 = millis(), last_rtc = 0;
    float rate = 0;
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(kImuPeriodMs));
        const uint32_t now = millis();

        if (s_imu_ok && s_imu.getDataReady()) {
            float a[3], g[3];
            if (s_imu.getAccelerometer(a[0], a[1], a[2]) && s_imu.getGyroscope(g[0], g[1], g[2])) {
                ++samples;
                if (s_calibrate_request) {
                    s_calibrate_request = false;
                    calib_count = 0;
                    calib_sum[0] = calib_sum[1] = calib_sum[2] = 0;
                }
                if (calib_count >= 0) {
                    for (int i = 0; i < 3; ++i) calib_sum[i] += g[i];
                    if (++calib_count >= kCalibrationSamples) {
                        for (int i = 0; i < 3; ++i) bias[i] = calib_sum[i] / kCalibrationSamples;
                        calib_count = -1;
                        ESP_LOGI(TAG, "Biais gyro : %.2f %.2f %.2f °/s", bias[0], bias[1], bias[2]);
                    }
                }
                for (int i = 0; i < 3; ++i) {
                    g[i] -= bias[i];
                    acc[i] = first ? a[i] : acc[i] + kFilterAlpha * (a[i] - acc[i]);
                    gyr[i] = first ? g[i] : gyr[i] + kFilterAlpha * (g[i] - gyr[i]);
                }
                first = false;
            }
        }

        if (now - last_rtc >= 1000) {
            last_rtc = now;
            const float temp = s_imu_ok ? s_imu.getTemperature_C() : 0;
            rate = samples * 1000.0f / (now - rate_t0);
            samples = 0;
            rate_t0 = now;
            if (s_clock.present) {
                if (s_rtc_write_request) {
                    s_rtc_write_request = false;
                    write_rtc(s_rtc_write_value);
                } else {
                    read_rtc();
                }
            }
            portENTER_CRITICAL(&s_lock);
            s_motion.temp_c = temp;
            s_motion.rate_hz = rate;
            portEXIT_CRITICAL(&s_lock);
        }

        portENTER_CRITICAL(&s_lock);
        s_motion.valid = s_imu_ok && !first;
        s_motion.ax = acc[0]; s_motion.ay = acc[1]; s_motion.az = acc[2];
        s_motion.gx = gyr[0]; s_motion.gy = gyr[1]; s_motion.gz = gyr[2];
        s_motion.calibrating = calib_count >= 0;
        portEXIT_CRITICAL(&s_lock);
    }
}

}  // namespace

void start() {
    xTaskCreatePinnedToCore(sensor_task, "sensors", 4096, nullptr, 4, nullptr, 0);
}

Motion motion() {
    portENTER_CRITICAL(&s_lock);
    Motion m = s_motion;
    portEXIT_CRITICAL(&s_lock);
    return m;
}

Clock clock() {
    portENTER_CRITICAL(&s_lock);
    Clock c = s_clock;
    portEXIT_CRITICAL(&s_lock);
    return c;
}

void calibrate_gyro() { s_calibrate_request = true; }

void set_rtc(time_t utc) {
    s_rtc_write_value = utc;
    s_rtc_write_request = true;
}

time_t utc_from_tm(const struct tm &t) {
    // Jours depuis 1970-01-01 (algorithme « days from civil » de H. Hinnant)
    int y = t.tm_year + 1900;
    const int m = t.tm_mon + 1;
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + t.tm_mday - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long days = static_cast<long>(era) * 146097 + static_cast<long>(doe) - 719468;
    return static_cast<time_t>(days) * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec;
}

}  // namespace sensors
