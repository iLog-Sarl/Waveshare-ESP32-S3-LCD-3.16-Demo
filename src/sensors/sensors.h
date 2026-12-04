// Capteurs du bus I2C : centrale inertielle QMI8658 et horloge PCF85063.
//
// Une seule tâche possède le bus (pas de conflit d'accès) : elle lit l'IMU à
// 100 Hz, l'horloge une fois par seconde, et publie des copies que l'interface
// lit sans attendre.
#pragma once

#include <stdint.h>
#include <time.h>

namespace sensors {

struct Motion {
    bool valid = false;
    float ax = 0, ay = 0, az = 0;  // accélération, g (filtrée)
    float gx = 0, gy = 0, gz = 0;  // vitesse angulaire, °/s (filtrée, biais retiré)
    float temp_c = 0;              // température de la puce IMU
    float rate_hz = 0;             // cadence de lecture effective
    bool calibrating = false;
};

struct Clock {
    bool present = false;      // PCF85063 détecté
    bool valid = false;        // heure fiable (pas de perte d'alimentation)
    time_t utc = 0;            // dernière lecture, UTC
};

// Démarre la tâche capteurs (cœur 0).
void start();

Motion motion();
Clock clock();

// Mesure le biais du gyroscope (carte immobile ~1 s).
void calibrate_gyro();

// Écrit l'heure UTC dans l'horloge (après synchronisation NTP).
void set_rtc(time_t utc);

// Conversion UTC sans dépendre du fuseau (newlib n'a pas timegm).
time_t utc_from_tm(const struct tm &t);

}  // namespace sensors
