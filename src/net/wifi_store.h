// Réseaux WiFi enregistrés, du réseau par défaut (le premier) au moins récent.
// Gardés en mémoire permanente (NVS) au format JSON par network.cpp.
// Sans dépendance au matériel (testable sur PC).
#pragma once

#include <stddef.h>

#include <string>
#include <vector>

namespace net {

constexpr size_t kMaxNetworks = 8;  // au-delà, le moins récent est oublié

struct WifiNetwork {
    std::string ssid;
    std::string pass;  // vide : réseau ouvert
};

class NetworkList {
public:
    const std::vector<WifiNetwork> &all() const { return nets_; }
    bool empty() const { return nets_.empty(); }
    const WifiNetwork *find(const std::string &ssid) const;
    int index_of(const std::string &ssid) const;  // -1 si absent

    // Met le réseau en tête (réseau par défaut), en remplaçant son mot de passe
    // s'il y était déjà. Vrai si la liste a changé.
    bool put_first(const std::string &ssid, const std::string &pass);

    // Ajoute le réseau en dernier s'il n'y est pas (réseau de secrets.h)
    void add_last(const std::string &ssid, const std::string &pass);

    // Réseaux enregistrés présents dans `visible`, dans l'ordre de la liste
    // (indices dans all()) : ceux à essayer, le réseau par défaut d'abord.
    std::vector<size_t> candidates(const std::vector<std::string> &visible) const;

    // {"nets":[{"s":"ssid","p":"mot de passe"},…]}
    std::string to_json() const;
    // Faux si le JSON est invalide (la liste est alors vidée). Les entrées sans nom
    // sont ignorées, de même que les doublons et le surplus au-delà de kMaxNetworks.
    bool from_json(const char *json, size_t len);

private:
    std::vector<WifiNetwork> nets_;
};

}  // namespace net
