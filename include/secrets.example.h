// Modèle des identifiants WiFi.
// Copier ce fichier en include/secrets.h (ignoré par Git) et le remplir.
// Sans secrets.h, le démonstrateur fonctionne hors ligne (pas de météo ni de NTP).
#pragma once

#define WIFI_SSID     "MonReseau"
#define WIFI_PASSWORD "MonMotDePasse"

// Fuseau pour l'heure affichée dans l'en-tête (format POSIX TZ)
#define LOCAL_TZ      "CET-1CEST,M3.5.0,M10.5.0/3"
