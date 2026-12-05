// Récupération du WiFi : sans le réseau connu pendant 2 min (au démarrage ou après
// une perte), la carte ouvre un point d'accès avec une page de réglage. Elle
// reteste le réseau connu chaque minute et ferme le point d'accès dès qu'il revient.
// Logique sans dépendance au matériel (testable sur PC) ; network.cpp l'applique.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace net {

constexpr uint32_t kApAfterMs = 2 * 60 * 1000;  // réseau absent depuis 2 min → point d'accès
constexpr uint32_t kRetestMs = 60 * 1000;       // point d'accès ouvert : retest chaque minute
constexpr uint32_t kPagePauseMs = 2 * 60 * 1000;  // page utilisée : pas de retest pendant 2 min

class Recovery {
public:
    enum class Action : uint8_t {
        None,
        StartAp,  // ouvrir le point d'accès
        StopAp,   // connecté au réseau connu : fermer le point d'accès
        Retest,   // chercher le réseau connu (et rafraîchir la liste des réseaux visibles)
    };

    // À appeler régulièrement. `now` en ms (millis(), débordement compris).
    // Sans réseau connu, le point d'accès s'ouvre tout de suite.
    Action update(uint32_t now, bool connected, bool has_credentials);

    // Ouvre le point d'accès au prochain update(), même connecté (commande série a)
    void force_ap() { force_ = true; }

    // Page de réglage ouverte ou envoyée : le retest attend kPagePauseMs. Un essai de
    // connexion fait changer de canal la radio et couperait le téléphone en pleine saisie.
    void page_used(uint32_t now);

    bool ap_active() const { return ap_; }

private:
    Action open_ap(uint32_t now);

    bool ap_ = false;
    bool force_ = false;
    bool lost_ = false;  // réseau absent, depuis lost_since_
    uint32_t lost_since_ = 0;
    uint32_t next_retest_ = 0;
};

// Nom du point d'accès : « DémonstrateurESP32- » + 4 derniers chiffres hexadécimaux
// de l'adresse MAC (celle affichée sur la page Wi-Fi du tableau Système)
void ap_ssid(const uint8_t mac[6], char *out, size_t size);

}  // namespace net
