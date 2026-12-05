# Démonstrateur graphique — Waveshare ESP32-S3-LCD-3.16

Mini-projet PlatformIO (VS Code) qui montre les capacités graphiques de la carte
Waveshare ESP32-S3-LCD-3.16 (écran 3,16" 320 × 820, utilisé ici **en paysage 820 × 320**).
Interface LVGL 9, police TrueType rendue à la volée, écran rafraîchi à ~40 images/s.

Fiche technique de la carte (brochage, pièges, sources) : [docs/CARTE.md](docs/CARTE.md).

L'écran (brochage, init ST7701, réglages des tampons de rebond et de la fréquence pixel,
liaison LVGL, diagnostic) est dans la bibliothèque **WsLcd316Display**, dépôt à part
`repos\Arduino\libraries\WsLcd316Display`, référencée par `symlink://` : c'est elle qu'un nouveau
projet sur cette carte reprend. Ce projet la met à l'épreuve.

## Les trois tableaux

Un seul bouton : **BOOT**.

| Geste | Effet |
|---|---|
| clic | action du tableau affiché |
| double clic | tableau suivant (glissement vertical) |
| appui long (0,8 s) | luminosité 100 % → 50 % → 20 % |

Sans action sur le bouton pendant **30 s**, le tableau suivant s'affiche (le décompte
repart à chaque clic et à chaque changement de tableau).

1. **Météo du monde** : Sierre, Paris, Londres, New York, Pékin, Téhéran.
   Une carte par ville : pictogramme **animé** dessiné en primitives LVGL (soleil qui
   tourne, nuages qui dérivent, pluie, neige, éclairs, brouillard, lune et étoiles la nuit),
   fond en dégradé selon le temps, température, ressenti, min/max, heure locale de la
   ville, humidité, vent avec flèche orientée, pression, courbe des 24 prochaines heures.
   **Clic : ville suivante, en glissant.** Données Open-Meteo (sans clé), toutes les 10 min.
2. **Accélération & gyroscope** (QMI8658, 100 Hz) :
   - trièdre X/Y/Z en perspective dont chaque axe **s'allonge proportionnellement à
     l'accélération** (repères à ± 1 g), plus la résultante en blanc ;
   - gyroscope : trois **arcs symétriques** dont l'ouverture suit la vitesse angulaire,
     et les courbes des 3 dernières secondes ;
   - niveau à bulle, roulis et tangage.
   **Clic : calibration du gyroscope** (poser la carte immobile 1 s).
3. **Système ESP32-S3**, en trois pages pleine largeur qui glissent **toutes les 15 s
   ou au clic** (un trait sous la page montre le temps restant) :
   - *Processeur* : température de la puce (jauge), puce, cœurs et fréquence, durée de
     marche, tâches FreeRTOS, cause du dernier redémarrage, radio, versions ;
   - *Mémoire* : SRAM, PSRAM et place du programme en jauges ; flash, plus grand bloc
     libre, minimum atteint, pile de la tâche LVGL ;
   - *Liaisons* : Wi-Fi (réseau, signal, IP, MAC), tension système, horloge PCF85063,
     relevés Open-Meteo réussis / échoués, heure réseau.

## Mise en route

1. Installer VS Code et l'extension **PlatformIO IDE**, puis ouvrir ce dossier.
2. Copier `include/secrets.example.h` en `include/secrets.h` et y mettre le SSID et le
   mot de passe Wi-Fi. Sans ce fichier, tout fonctionne sauf la météo et l'heure NTP.
3. Brancher la carte en USB-C, puis **Upload** (barre PlatformIO) ou :
   ```
   pio run -t upload
   pio device monitor
   ```
   Si le port ne répond pas : maintenir **BOOT**, appuyer sur **RST**, relâcher BOOT.

Le premier `pio run` télécharge la plateforme pioarduino (core Arduino 3.3.11 /
ESP-IDF 5.5) et les bibliothèques : depuis VS Code ou PowerShell plutôt que Git Bash.
Le dépôt `WsLcd316Display` doit être présent dans `repos\Arduino\libraries`
(`..\..\libraries\WsLcd316Display` depuis ce dossier).

La compilation se fait dans `%USERPROFILE%\pio-build\DemoLCD316` (`workspace_dir`) :
l'éditeur de liens xtensa échoue sur le chemin du projet, qui contient un accent (« Démos »).

## Configuration PlatformIO

- Plateforme **pioarduino 55.03.311** (le registre officiel `espressif32` reste au core 2.x).
- Carte `esp32-s3-devkitc1-n16r8` : 16 Mo flash QIO, 8 Mo PSRAM **octale** (`qio_opi`),
  partitions `default_16MB.csv`, USB CDC au démarrage.
- Bibliothèques (versions validées par Waveshare) : `lvgl/lvgl@9.3.0`,
  `lewisxhe/SensorLib@0.3.1`, `bblanchon/ArduinoJson@^7.4.2` ; et
  `symlink://../../libraries/WsLcd316Display` pour l'écran.
- LVGL est réglé dans [include/lv_conf.h](include/lv_conf.h) (TinyTTF, moniteur de
  performances, allocateur intégré dont la réserve de 2 Mo est en PSRAM).

## Organisation du code

```
src/
  main.cpp                démarrage des tâches, commandes série de diagnostic
  input/button.*          clic / double clic / appui long (logique testable sur PC)
  input/button_reader.*   lecture du bouton dans sa tâche (5 ms), file d'événements
  sensors/sensors.*       tâche I2C : QMI8658 à 100 Hz, PCF85063
  net/network.*           tâche réseau : Wi-Fi, NTP → RTC, relevés Open-Meteo
  weather/weather.*       villes, codes WMO, analyse JSON (testable sur PC)
  ui/                     thème, pictogrammes animés, les trois tableaux
  fonts/                  police Montserrat embarquée (générée)
assets/fonts/             Montserrat-Medium.ttf + licence OFL
tools/ttf_to_c.py         régénère src/fonts/font_montserrat_ttf.c
test/                     tests Unity sur PC : pio test -e native

..\..\libraries\WsLcd316Display\   bibliothèque de l'écran (namespace ws316) :
  ws316_board.h           brochage et timings de la carte
  ws316_st7701.*          init ST7701 (SPI 3 fils logiciel) + panneau RGB esp_lcd
  ws316_lvgl_port.*       LVGL ↔ écran : rotation paysage, tâche de rendu, verrou, rétroéclairage
  ws316_diag.*            sonde de latence du cœur 1 (commande d), mesure de recopie (commande p)
```

## Choix techniques

- **Paysage par logiciel** : le contrôleur RGB ne pivote pas l'image. LVGL dessine dans
  un tampon de 16 lignes en SRAM, la fonction de vidage le tourne de 90° puis le copie
  dans l'image en PSRAM. Pour retourner l'affichage de 180°, appeler
  `lvgl_port_init(LV_DISPLAY_ROTATION_270)` dans `src/main.cpp`.
- **Tampons de rebond de 41 lignes, pixel à 14 MHz** : l'écran lit deux tampons en SRAM
  qu'une interruption remplit depuis l'image en PSRAM. Mesuré sur la carte : la recopie de
  41 lignes prend ~430 µs. À 18 MHz (valeur Waveshare) l'écran consomme un tampon en
  879 µs ; au moindre retard de l'interruption, des bandes verticales parasites apparaissent
  et l'image se décale de quelques millimètres (surtout visible sur le tableau Système).
  À 14 MHz (~40 images/s) elle a 1,13 ms. Avec les 10 lignes de la démo, la marge n'était
  que de 0,2 ms (image qui saute sur les tableaux animés). Sans tampons de rebond (DMA
  direct depuis la PSRAM), l'image saute en permanence : la PSRAM ne suit pas.
  Détail des essais et méthode pour une autre dalle : README de WsLcd316Display.
- **Journal et commandes série** (115200 bauds) : cause du dernier redémarrage (`[boot]`),
  mémoire et occupation de la réserve LVGL chaque minute (`[mem]`), Wi-Fi, heure et météo
  (`[net]`), changement de tableau (`[ui]`). Commandes : `n` tableau suivant, `c` clic,
  `l` appui long, `f` moniteur de performances LVGL (images/s, charge CPU), `m` mémoire, `d` latence des interruptions du cœur 1 toutes les 2 s
  (sonde à 4 kHz), `p` durée d'une recopie PSRAM → SRAM, comparée au budget par tampon. Une erreur interne de LVGL appelle
  `abort()` : redémarrage avec trace plutôt qu'écran figé. Sous Windows, ouvrir le port
  avec DTR/RTS actifs (réglage par défaut de pyserial) peut redémarrer la carte.
- **Police TrueType** (TinyTTF) : les polices compilées de LVGL n'ont pas d'accents
  (« Pékin », « Téhéran »). Montserrat est embarquée telle quelle et rendue à toute taille ;
  les symboles LVGL (`LV_SYMBOL_*`) passent directement à la police intégrée de repli.
- **Mémoire LVGL en PSRAM** : avec le `malloc()` de la libc, tout bloc de moins de 4 Ko
  partait en SRAM interne (91 Ko libres une fois l'interface construite) ; avec
  l'allocateur intégré de LVGL et sa réserve en PSRAM, il reste ~190 Ko pour le Wi-Fi et le TLS.
- **Une tâche par bus** : l'I2C et le réseau ont chacun leur tâche sur le cœur 0, l'interface
  lit des copies de leurs données sans jamais attendre.
- **Bouton lu hors de LVGL** : une tâche l'échantillonne toutes les 5 ms et dépose les
  événements dans une file. Lu depuis un minuteur LVGL, il ne l'était qu'entre deux rendus :
  sur le tableau Mouvement, qui redessine beaucoup, le court relâchement d'un double clic
  passait inaperçu et le double clic devenait un clic (remise à zéro du gyroscope).
- **HTTPS sans vérification de certificat** pour Open-Meteo : données publiques, aucun secret
  transmis ; un magasin de certificats racine serait nécessaire pour vérifier le serveur.

## Essai sur la carte

Vérifié sur la carte (journal série) : démarrage sans erreur, QMI8658 et PCF85063 présents,
SRAM libre ~110 Ko avec le Wi-Fi, PSRAM libre ~5,4 Mo une fois l'interface construite ;
Wi-Fi connecté, météo des 6 villes reçue en HTTPS, heure NTP reçue (lignes `[net]` du
journal). Les avertissements `Wire.cpp … Bus already started in Master Mode` viennent de
SensorLib, qui rappelle `Wire.begin()` sur le bus déjà ouvert : sans effet.

Vérifié à l'écran (2026-12-05) : affichage stable sur les trois tableaux (tampons de rebond
de 41 lignes, pixel à 14 MHz), double clic qui fait le tour des tableaux.

Après le passage à WsLcd316Display (2026-12-05), vérifié au journal série : mêmes valeurs
(SRAM libre 111 Ko, recopie de 41 lignes 436 µs pour un budget de 1130 µs), Wi-Fi, météo
et NTP reçus.

Reste à regarder à l'écran :

- sens du paysage (argument de `lvgl_port_init()`) ;
- orientation des axes de l'IMU par rapport à l'écran : si la bulle part du mauvais côté,
  ajuster `kScreenRightAxis/Sign` et `kScreenUpAxis/Sign` dans `src/ui/screen_motion.cpp`.
