// Page de réglage servie par le point d'accès : nom du réseau (SSID) et mot de passe.
// Sans dépendance au matériel (testable sur PC) ; network.cpp la sert.
#pragma once

#include <string>
#include <vector>

namespace net {
namespace portal {

// nullptr si les identifiants sont acceptables, sinon le message d'erreur
const char *check_credentials(const std::string &ssid, const std::string &password);

// Échappe & < > " ' pour insérer un texte dans la page
std::string html_escape(const std::string &text);

struct FormInfo {
    std::string device;                // nom du point d'accès
    std::vector<std::string> known;    // réseaux enregistrés, celui par défaut d'abord
    std::string message;               // résultat du dernier essai ("" : aucun)
    bool message_is_error = false;
    std::vector<std::string> visible;  // réseaux vus au dernier balayage, du plus fort au plus faible
};

// Formulaire (GET /, ou POST /save refusé)
std::string form_page(const FormInfo &info);

// Réponse à un POST /save accepté : la carte essaie le réseau
std::string connecting_page(const std::string &ssid);

}  // namespace portal
}  // namespace net
