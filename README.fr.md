# Démonstrateur graphique — Waveshare ESP32-S3-LCD-3.16

*English version: [README.md](README.md)*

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
| appui long (0,8 s) | **fige l'affichage** (plus aucun changement automatique) / relance le défilement |

Sans action sur le bouton pendant **30 s**, le tableau suivant s'affiche (le décompte
repart à chaque clic et à chaque changement de tableau). Un **trait jaune de 1 px**, au
bord droit de l'écran, descend pendant ces 30 s et remonte à chaque action sur le bouton.
Affichage figé : le trait disparaît et les barres de temps restent vides ; les valeurs
continuent d'être mises à jour, et clic / double clic fonctionnent toujours.

1. **Météo du monde** : Veyras, Paris, Londres, New York, Pékin, Rasht ; la liste se
   change dans [config/cities.json](config/cities.json) (voir
   [Villes de la météo](#villes-de-la-météo)). Puis **2 villes connues tirées au sort**
   parmi une centaine, renouvelées à chaque relevé.
   Une carte par ville : pictogramme **animé** dessiné en primitives LVGL (soleil qui
   tourne, nuages qui dérivent, pluie, neige, éclairs, brouillard, lune et étoiles la nuit),
   fond en dégradé selon le temps, température, ressenti, min/max, heure locale de la
   ville, humidité, vent avec flèche orientée, pression, courbe des 24 prochaines heures.
   **Ville suivante toutes les 5 s (3,75 s avec 8 villes) ou au clic, en glissant** (une barre
   bleue en bas montre le temps restant) ; chaque passage commence par la première ville.
   Données Open-Meteo (sans clé), toutes les 10 min.
2. **Accélération & gyroscope** (QMI8658, 100 Hz) :
   - trièdre X/Y/Z en perspective dont chaque axe **s'allonge proportionnellement à
     l'accélération** (repères à ± 1 g), plus la résultante en blanc ;
   - gyroscope : trois **arcs symétriques** dont l'ouverture suit la vitesse angulaire,
     et les courbes des 3 dernières secondes ;
   - niveau à bulle, roulis et tangage.
   **Clic : calibration du gyroscope** (poser la carte immobile 1 s).
3. **Système ESP32-S3**, en quatre pages pleine largeur qui changent d'un coup **toutes
   les 15 s ou au clic** (un trait sous la page montre le temps restant ; chaque passage
   reprend à la page qui suit la dernière vue) :
   - *Processeur* : température de la puce (jauge), puce, cœurs et fréquence, durée de
     marche, tâches FreeRTOS, cause du dernier redémarrage, radio, versions ;
   - *Mémoire* : SRAM, PSRAM et place du programme en jauges ; flash, plus grand bloc
     libre, minimum atteint, pile de la tâche LVGL ;
   - *Wi-Fi* : réseau, signal, IP, MAC, et **courbe animée de la réception (dBm)** sur les
     2 dernières minutes, relevée chaque seconde même quand la page n'est pas affichée ;
   - *Horloge & services* : horloge PCF85063, heure réseau, relevés Open-Meteo réussis /
     échoués, tension système, et une **horloge à aiguilles** (heure locale) à droite.

   Les pages ne glissent plus : faire glisser une page de 800 × 236 demandait de la
   redessiner à chaque image, ce qui saccadait.

## Mise en route

1. Installer VS Code et l'extension **PlatformIO IDE**, puis ouvrir ce dossier.
2. Copier `include/secrets.example.h` en `include/secrets.h` et y mettre le SSID et le
   mot de passe Wi-Fi, ainsi que le mot de passe du point d'accès de récupération
   (`WIFI_AP_PASSWORD`). Sans ce fichier, la carte ouvre tout de suite son point d'accès
   et le réseau se saisit sur sa page (voir [WiFi : point d'accès de récupération](#wifi--réseaux-enregistrés-et-point-daccès-de-récupération)).
3. Brancher la carte en USB-C, puis **Upload** (barre PlatformIO) ou :
   ```
   pio run -t upload
   pio device monitor
   ```
   Si le port ne répond pas : maintenir **BOOT**, appuyer sur **RST**, relâcher BOOT.

Le premier `pio run` télécharge la plateforme pioarduino (core Arduino 3.3.11 /
ESP-IDF 5.5) et les bibliothèques : depuis VS Code ou PowerShell plutôt que Git Bash.
Le dépôt `WsLcd316Display` doit être présent dans `repos\Arduino\libraries`
(`..\..\libraries\WsLcd316Display` depuis ce dossier), par exemple :

```
repos\Arduino\Démos>      git clone https://github.com/iLog-Sarl/Waveshare-ESP32-S3-LCD-3.16-Demo.git "Waweshare ESP32-S3_LCD_3.16"
repos\Arduino\libraries>  git clone https://github.com/iLog-Sarl/WsLcd316Display.git
```

La compilation se fait dans `%USERPROFILE%\pio-build\DemoLCD316` (`workspace_dir`) :
l'éditeur de liens xtensa échoue sur le chemin du projet, qui contient un accent (« Démos »).

## Villes de la météo

Les listes sont dans **[config/cities.json](config/cities.json)** : `cities`, les villes
fixes, et `random`, le réservoir du tirage au sort (106 villes connues du monde entier) :

```json
{
  "cities": [
    { "name": "Veyras",   "country": "Suisse",      "lat":  46.3021, "lon":   7.5362 },
    { "name": "Paris",    "country": "France",      "lat":  48.8566, "lon":   2.3522 },
    …
  ],
  "random": [
    { "name": "Rome",     "country": "Italie",      "lat":  41.8919, "lon":  12.5113 },
    …
  ]
}
```

- `name` : nom affiché (obligatoire) ; `country` : pays, affiché sous le nom
  (facultatif) ; `lat` / `lon` : coordonnées en degrés décimaux (nord et est positifs),
  envoyées à Open-Meteo, qui en déduit aussi le fuseau horaire de la ville.
- Les villes fixes s'affichent dans l'ordre du fichier ; la première ouvre chaque passage
  sur le tableau.
- 8 villes fixes au plus (les suivantes sont ignorées). Nom et pays de 31 octets au plus (une
  lettre accentuée en compte 2), sinon ils sont tronqués ; des noms courts tiennent mieux
  sur la carte.
- **2 villes tirées dans `random`** suivent les villes fixes, tirées à nouveau à chaque
  relevé (toutes les 10 min, ou commande série `w`), deux différentes à chaque fois, avec
  le générateur aléatoire matériel de l'ESP32. Leurs points dans l'indicateur sont creux.
  Une ville du réservoir qui est aussi une ville fixe est écartée ; 200 villes au plus
  dans le réservoir. Le nom affiché vient du même relevé que la météo : les deux vont
  toujours ensemble. En 36 px, un nom doit rester sous ~268 px pour ne pas toucher la
  colonne de droite (« Johannesburg » fait 265 px).
- Temps par ville : 5 s, réduit pour que toutes les villes tiennent dans les 30 s du
  tableau (3,75 s pour 6 + 2 villes, 3 s pour 8 + 2).
- Le fichier est **embarqué dans le firmware à la compilation**
  (`board_build.embed_txtfiles` dans `platformio.ini`) : après une modification, téléverser
  à nouveau. Au démarrage, le journal série liste les villes lues
  (`[meteo] 6 ville(s) lue(s) dans config/cities.json : Veyras, Paris, … ; 106 pour le
  tirage au sort`). Une ville sans
  nom ou aux coordonnées invalides est ignorée ; si le fichier est illisible, le tableau
  n'affiche que Veyras et le journal le signale (`[meteo] ERREUR`).
- `pio test -e native` vérifie aussi que le fichier livré se lit.

## WiFi : réseaux enregistrés et point d'accès de récupération

**Réseaux enregistrés** : la carte garde en mémoire permanente (NVS) tous les réseaux
saisis sur la page du point d'accès, jusqu'à 8, plus celui de `include/secrets.h`.

- Le **réseau par défaut** est essayé d'abord, au démarrage comme après une perte.
- S'il ne se connecte pas (15 s, avec jusqu'à 2 relances : le routeur refuse parfois la
  première authentification d'un signal faible), la carte balaye les canaux (~4 s) et
  essaie **les autres réseaux enregistrés visibles**, dans l'ordre de la liste. Puis elle
  recommence.
- Un réseau **connecté depuis plus d'une minute devient le réseau par défaut** : c'est
  lui qui sera essayé en premier à la prochaine connexion. La liste n'est écrite en flash
  que si elle change (voir plus bas).
- Au-delà de 8 réseaux, le moins récemment utilisé comme réseau par défaut est oublié.

**Point d'accès de récupération** :

- **Aucun réseau enregistré joignable depuis 2 min** (au démarrage ou après une perte) :
  la carte ouvre un point d'accès **`DémonstrateurESP32-XXXX`**, où `XXXX` sont les
  4 derniers chiffres de l'adresse MAC (affichée sur la page Wi-Fi du tableau Système).
  Mot de passe : `WIFI_AP_PASSWORD` dans `include/secrets.h` (« demonstrateur » sans ce
  fichier). Sans aucun réseau enregistré, le point d'accès s'ouvre tout de suite.
- **Retest chaque minute** : la carte balaye les canaux ; elle essaie les réseaux
  enregistrés visibles et ferme le point d'accès dès que l'un d'eux se connecte.
- **Page de réglage** : se connecter au point d'accès avec un téléphone ; la page s'ouvre
  d'elle-même (portail captif), sinon aller sur **http://192.168.4.1**. Elle liste les
  réseaux enregistrés et propose ceux vus au dernier balayage ; saisir le nom du réseau
  et son mot de passe (vide pour un réseau ouvert). La carte essaie le réseau **avant**
  de l'enregistrer : si la connexion réussit, elle l'ajoute comme réseau par défaut et
  redémarre ; sinon le point d'accès reste ouvert et la page indique l'erreur (réseau
  introuvable, mot de passe refusé). Saisir un réseau déjà enregistré remplace son mot de
  passe.
- Tant que la page sert (ouverte ou envoyée), le retest attend 2 min : un essai de
  connexion fait changer de canal la radio et couperait le téléphone en pleine saisie.
- À l'écran : icône Wi-Fi de l'en-tête en bleu, message à l'ouverture, encadré avec le
  nom du point d'accès et l'adresse de la page sur la page Wi-Fi du tableau Système.
- Pour essayer sans couper son routeur : commande série `a` (point d'accès tout de
  suite). Si un réseau enregistré est là, le retest le retrouve à la minute suivante, ou
  2 min après la dernière utilisation de la page.

**Écritures en flash** : une écriture coupe le cache, et l'interruption qui alimente
l'écran attend (voir Choix techniques). La liste n'est donc écrite que lorsqu'elle change :
un réseau saisi sur la page (la carte redémarre juste après), ou un autre réseau qui
devient celui par défaut. Mesuré sur la carte autour d'une écriture : jusqu'à 1,7 ms entre
deux interruptions de l'écran, pour un budget de 1,13 ms (0,8 à 1 ms d'habitude) : un bref
défaut d'image est possible à ce moment, qui reste rare.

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
  net/network.*           tâche réseau : Wi-Fi, NTP → RTC, relevés Open-Meteo, point d'accès
  net/wifi_recovery.*     délais du point d'accès de récupération (testable sur PC)
  net/wifi_store.*        réseaux enregistrés : ordre, réseau par défaut, JSON (testable sur PC)
  net/portal_page.*       page de réglage du point d'accès (testable sur PC)
  weather/weather.*       listes des villes, tirage au sort, codes WMO, analyse JSON (testable sur PC)
  ui/                     thème, pictogrammes animés, les trois tableaux
  fonts/                  police Montserrat embarquée (générée)
config/cities.json        villes de la météo (embarqué dans le firmware)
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
  villes lues dans `config/cities.json` (`[meteo]`), mémoire et occupation de la réserve LVGL chaque minute (`[mem]`), Wi-Fi, heure et météo
  (`[net]`), changements de tableau, ville, page et affichage figé (`[ui]`). Commandes : `n` tableau suivant, `c` clic,
  `l` appui long (fige / relance), `f` moniteur de performances LVGL (images/s, charge CPU), `m` mémoire,
  `b` cause du dernier redémarrage, `d` toutes les 2 s : latence des interruptions du cœur 1
  (sonde à 4 kHz) et charge du rendu (part du cœur 1, plus long passage, pixels recopiés),
  `p` durée d'une recopie PSRAM → SRAM, comparée au budget par tampon, `a` point d'accès
  Wi-Fi tout de suite, `w` relevé météo tout de suite (nouveau tirage au sort), `s` réseaux Wi-Fi vus par la
  carte (2,4 GHz seulement). Une
  erreur interne de LVGL appelle
  `abort()` : redémarrage avec trace plutôt qu'écran figé. Sous Windows, ouvrir le port
  avec DTR/RTS actifs (réglage par défaut de pyserial) peut redémarrer la carte.
- **Police TrueType** (TinyTTF) : les polices compilées de LVGL n'ont pas d'accents
  (« Pékin », « États-Unis »). Montserrat est embarquée telle quelle et rendue à toute taille ;
  les symboles LVGL (`LV_SYMBOL_*`) passent directement à la police intégrée de repli.
- **Rendu léger pour l'écran** : la flash (police TrueType) et la PSRAM (image) partagent le
  même bus, et un rendu trop gourmand retarde la recopie des tampons de rebond : l'image se
  décale. D'où : pas de crénage (TinyTTF relisait la police en flash pour chaque paire de
  lettres) ; caches de glyphes assez grands, et chaque tableau dessiné une fois au démarrage,
  écran éteint (~1,8 s), pour qu'aucun glyphe ne soit tracé pendant un changement de
  tableau ; textes changés seulement s'ils diffèrent ; aiguilles de l'horloge dans des
  cadres serrés. L'heure de l'en-tête a une case de largeur fixe par chiffre : elle ne
  bouge plus. Les textes qui n'apparaissent que plus tard comptent aussi : le tableau Météo
  trace aussi au démarrage chaque glyphe des noms et pays de `config/cities.json`,
  réservoir du tirage compris (57 glyphes en 36 px, 59 en 18 px). Sans cela, une ville
  tirée comme « Cuzco » faisait tracer ses lettres pendant le glissement, et l'image se
  décalait de nouveau. Mesures : README de WsLcd316Display.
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

Point d'accès de récupération (2026-12-05), vérifié au journal série : commande `a` →
point d'accès ouvert ; retest une minute plus tard → réseau connu vu, connexion en 1,6 à
5 s, point d'accès fermé. Latence des interruptions du cœur 1 ≤ 1,09 ms pendant tout
l'essai (budget 1,13 ms).

Réseaux enregistrés (2026-12-05), vérifié au journal série avec un firmware d'essai dont le
réseau par défaut était absent : « pas de connexion » au bout de 15 s, puis balayage et
connexion à l'autre réseau enregistré. Connecté depuis une minute → « réseau par défaut,
liste enregistrée ».

Villes tirées au sort (2026-12-05), vérifié au journal série : 106 villes du réservoir
lues, météo des 8 villes reçue (12 Ko), les 8 affichées dans les 30 s, deux villes
différentes à chaque relevé (commande `w` : Panama et Lisbonne, puis São Paulo et
San Francisco, puis Stockholm et Tunis).

Point d'accès de récupération, déclenchement réel (2026-12-05), avec un firmware d'essai
dont le seul réseau enregistré n'existe pas : point d'accès ouvert à 120,8 s (2 min),
retest une minute plus tard (aucun réseau enregistré visible) ; la page a ensuite servi
depuis un téléphone : le réseau saisi était introuvable, et la page l'a dit (« réseau
introuvable »). La commande `s` a montré qu'il ne fait pas partie des 4 réseaux que la
carte voit en 2,4 GHz.

Second réseau ajouté depuis un téléphone (2026-12-05) : la page l'a essayé (connecté en
1,6 s), enregistré comme réseau par défaut, puis la carte a redémarré ; connexion en 3 s,
aussi après une coupure d'alimentation. Second réseau ensuite coupé : perte détectée,
réseau habituel connecté 5,3 s plus tard, et de nouveau réseau par défaut une minute
après (« liste enregistrée (2 réseaux) »).

Latence des interruptions de l'écran par tableau (2026-12-05, commande `d`, budget
1,13 ms) : Météo et Système surtout sous 1 ms ; le tableau Accélération est à la limite
(médiane 1,14 ms, max 1,22 ms) sans point d'accès, et a atteint 1,68 ms avec le point
d'accès ouvert.

Reste à regarder à l'écran :

- page de réglage avec un téléphone : un mauvais mot de passe (l'ajout d'un réseau et le
  cas « réseau introuvable » ont été vus), encadré du point d'accès sur la page Wi-Fi ;
- l'image sur le tableau Accélération (latence à la limite du budget, voir plus haut) ;
- l'image au moment où un autre réseau devient celui par défaut (écriture en flash) ;
- cartes des villes tirées (noms longs à côté de la colonne de droite) et points creux ;
- sens du paysage (argument de `lvgl_port_init()`) ;
- orientation des axes de l'IMU par rapport à l'écran : si la bulle part du mauvais côté,
  ajuster `kScreenRightAxis/Sign` et `kScreenUpAxis/Sign` dans `src/ui/screen_motion.cpp`.
