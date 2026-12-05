#include "wifi_store.h"

#include <ArduinoJson.h>

#include <algorithm>

namespace net {

int NetworkList::index_of(const std::string &ssid) const {
    for (size_t i = 0; i < nets_.size(); ++i) {
        if (nets_[i].ssid == ssid) return static_cast<int>(i);
    }
    return -1;
}

const WifiNetwork *NetworkList::find(const std::string &ssid) const {
    const int i = index_of(ssid);
    return i < 0 ? nullptr : &nets_[static_cast<size_t>(i)];
}

bool NetworkList::put_first(const std::string &ssid, const std::string &pass) {
    const int i = index_of(ssid);
    if (i == 0 && nets_[0].pass == pass) return false;
    if (i > 0) nets_.erase(nets_.begin() + i);
    if (i == 0) {
        nets_[0].pass = pass;
    } else {
        nets_.insert(nets_.begin(), WifiNetwork{ssid, pass});
    }
    if (nets_.size() > kMaxNetworks) nets_.resize(kMaxNetworks);
    return true;
}

void NetworkList::add_last(const std::string &ssid, const std::string &pass) {
    if (ssid.empty() || index_of(ssid) >= 0 || nets_.size() >= kMaxNetworks) return;
    nets_.push_back(WifiNetwork{ssid, pass});
}

std::vector<size_t> NetworkList::candidates(const std::vector<std::string> &visible) const {
    std::vector<size_t> out;
    for (size_t i = 0; i < nets_.size(); ++i) {
        if (std::find(visible.begin(), visible.end(), nets_[i].ssid) != visible.end()) out.push_back(i);
    }
    return out;
}

std::string NetworkList::to_json() const {
    JsonDocument doc;
    JsonArray arr = doc["nets"].to<JsonArray>();
    for (const WifiNetwork &n : nets_) {
        JsonObject o = arr.add<JsonObject>();
        o["s"] = n.ssid;
        o["p"] = n.pass;
    }
    std::string out;
    serializeJson(doc, out);
    return out;
}

bool NetworkList::from_json(const char *json, size_t len) {
    nets_.clear();
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) return false;
    for (JsonObjectConst o : doc["nets"].as<JsonArrayConst>()) {
        const char *ssid = o["s"] | "";
        const char *pass = o["p"] | "";
        add_last(ssid, pass);
    }
    return true;
}

}  // namespace net
