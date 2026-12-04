# Waveshare ESP32-S3-LCD-3.16 — fiche technique

Données collectées le 2026-12-04 auprès du fabricant :

- le guide utilisateur (miroir Spotpear du wiki Waveshare, le wiki lui-même
  refusant les accès automatisés) ;
- le **code de démonstration officiel** `ESP32-S3-LCD-3.16-Demo.zip`
  (`https://files.waveshare.com/wiki/ESP32-S3-LCD-3.16/ESP32-S3-LCD-3.16-Demo.zip`),
  qui fait foi pour le brochage, la séquence d'initialisation et les timings.

## Caractéristiques

| Élément | Valeur |
|---|---|
| SoC | **ESP32-S3R8** : Xtensa LX7 double cœur, 240 MHz, Wi-Fi 2,4 GHz b/g/n, Bluetooth LE 5 |
| Mémoire | 512 Ko SRAM, 384 Ko ROM, **8 Mo PSRAM octale** (dans le boîtier), **16 Mo flash** QIO |
| Écran | IPS **3,16"**, **320 × 820** (portrait natif), 65 K couleurs |
| Contrôleur | **ST7701** : init par SPI 3 fils (9 bits), pixels en **RGB565 parallèle 16 bits** |
| IMU | **QMI8658** 6 axes (accéléro ± 2/4/8/16 g, gyro ± 16…2048 °/s), I2C `0x6B` |
| Horloge | **PCF85063** (RTC), I2C `0x51`, emplacement de pile de sauvegarde SH1.0 |
| Stockage | lecteur **TF** (microSD, FAT32), SDMMC 1 bit |
| Boutons | **BOOT** (GPIO0, seul bouton utilisable par le programme) et **RST** |
| Alimentation | USB-C (programmation + journal), connecteur batterie Li-ion 3,7 V MX1.25 (charge intégrée), interrupteur marche/arrêt |
| Connecteurs | I2C (PH1.0 4 br.), UART (PH1.0 4 br.), USB (MX1.25 4 br.), antenne céramique + IPEX (à ressouder) |

## Brochage (tiré de la démo Waveshare)

| Fonction | GPIO |
|---|---|
| LCD RGB — B0..B4 | 21, 5, 45, 48, 47 |
| LCD RGB — G0..G5 | 14, 13, 12, 11, 10, 9 |
| LCD RGB — R0..R4 | 17, 46, 3, 8, 18 |
| LCD DE / PCLK / VSYNC / HSYNC | 40 / 41 / 39 / 38 |
| LCD RESET | 16 |
| LCD SPI 3 fils CS / SCK / SDA | **0** / **2** / **1** (partagés, voir pièges) |
| Rétroéclairage (PWM, **actif bas**) | 6 |
| I2C SDA / SCL (IMU + RTC) | 15 / 7 |
| Bouton BOOT | 0 |
| Carte TF (SDMMC 1 bit) CLK / CMD / D0 | 1 / 2 / 42 |
| Tension système (ADC1 canal 3, pont ÷ 2) | 4 |

Timings RGB : PCLK 18 MHz, HSYNC pulse 6 / back 30 / front 30, VSYNC pulse 40 /
back 20 / front 20 → environ **52 images/s**.

## Logiciel recommandé par Waveshare

- Arduino-ESP32 **≥ 3.1.0** (« ESP32S3 Dev Module », PSRAM **OPI**, flash 16 Mo, USB CDC On Boot activé).
- LVGL **8.3.11** ou **9.3.0**, SensorLib **0.3.1** (Lewis He).
- ESP-IDF 5.3 pour les exemples IDF (programme d'usine `09_FactoryProgram`).
- Exemples : `01_ADC_Test`, `02_PCF85063_Test`, `03_QMI8658_Test`, `04_SD_Card`,
  `05_WIFI_AP`, `06_WIFI_STA`, `07_LVGL_V8_Test`, `08_LVGL_V9_Test`.

## Pièges

- **GPIO0, 1 et 2 sont partagés** entre l'init SPI du ST7701, le bouton BOOT et la
  carte TF. On n'envoie des commandes à l'écran qu'au démarrage, puis GPIO0 redevient
  l'entrée du bouton (c'est ce que fait le programme d'usine). Utiliser la carte TF
  pendant que BOOT est enfoncé enverrait des fronts d'horloge au ST7701.
- **Rétroéclairage inversé** : rapport cyclique 0 = pleine luminosité.
- **Pas de rotation matérielle** en RGB : le paysage (820 × 320) se fait par rotation
  logicielle des zones dessinées (LVGL `lv_draw_sw_rotate`).
- Le ST7701 ne connaît pas l'adressage par fenêtre : l'image entière vit dans un tampon
  en PSRAM (≈ 525 Ko) balayé en continu par le périphérique LCD_CAM. Le DMA ne peut pas la
  lire directement à ce débit (image qui saute en permanence) : des tampons de rebond en
  SRAM sont remplis par une interruption. Avec 320 px par ligne, la recopie d'un morceau
  prend une grande part du temps disponible (mesuré : ~430 µs pour 41 lignes, contre
  879 µs à 18 MHz) ; au moindre retard l'image se décale d'un morceau (bandes verticales
  en paysage). Ce projet prend 41 lignes (démo : 10) et un pixel à 14 MHz (démo : 18 MHz),
  réglages repris dans la bibliothèque WsLcd316Display.
- Orientation de l'IMU par rapport à l'écran non documentée : à vérifier sur la carte.

## Liens

- Produit : <https://www.waveshare.com/esp32-s3-lcd-3.16.htm>
- Wiki : <https://www.waveshare.com/wiki/ESP32-S3-LCD-3.16>
- Guide (miroir) : <https://spotpear.com/wiki/ESP32-S3-LCD-3.16-inch-LCD-Screen-320x820-SD-Display.html>
- Démo : <https://files.waveshare.com/wiki/ESP32-S3-LCD-3.16/ESP32-S3-LCD-3.16-Demo.zip>
- Fiches composants (liens du guide) : ST7701S, QMI8658C, PCF85063, ESP32-S3 sous
  `https://files.waveshare.com/wiki/common/`
