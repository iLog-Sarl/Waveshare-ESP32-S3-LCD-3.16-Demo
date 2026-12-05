// Modèle des identifiants WiFi.
// Copier ce fichier en include/secrets.h (ignoré par Git) et le remplir.
// Sans secrets.h, la carte ouvre tout de suite son point d'accès (mot de passe
// « demonstrateur ») : le réseau se saisit alors sur sa page, http://192.168.4.1.
#pragma once

// Réseau connu au départ (un réseau saisi sur la page du point d'accès le remplace)
#define WIFI_SSID     "MonReseau"
#define WIFI_PASSWORD "MonMotDePasse"

// Mot de passe du point d'accès de récupération (8 à 63 caractères)
#define WIFI_AP_PASSWORD "ChoisirUnMotDePasse"

// Fuseau pour l'heure affichée dans l'en-tête (format POSIX TZ)
#define LOCAL_TZ      "CET-1CEST,M3.5.0,M10.5.0/3"
