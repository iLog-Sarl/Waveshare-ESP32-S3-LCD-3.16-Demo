#include "portal_page.h"

namespace net {
namespace portal {

namespace {

const char kHead[] =
    "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";

const char kStyle[] =
    "<style>"
    "body{font-family:system-ui,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:24px}"
    "main{max-width:420px;margin:auto}"
    "h1{font-size:1.4em;margin:0 0 8px}"
    "p,small{color:#94a3b8}"
    "b{color:#e2e8f0}"
    "label{display:block;margin:16px 0 4px}"
    "input[type=text],input[type=password]{width:100%;box-sizing:border-box;padding:10px;font-size:1em;"
    "border-radius:8px;border:1px solid #334155;background:#1e293b;color:#e2e8f0}"
    "button{margin:20px 0;width:100%;padding:12px;font-size:1em;border:0;border-radius:8px;"
    "background:#38bdf8;color:#0f172a;font-weight:600}"
    ".err{color:#f87171}.ok{color:#4ade80}"
    "</style></head><body><main>";

const char kTail[] = "</main></body></html>";

}  // namespace

const char *check_credentials(const std::string &ssid, const std::string &password) {
    if (ssid.empty()) return "Indiquer le nom du réseau (SSID).";
    if (ssid.size() > 32) return "Nom de réseau trop long (32 octets au plus).";
    if (!password.empty() && password.size() < 8) {
        return "Mot de passe trop court : 8 caractères au moins (vide pour un réseau ouvert).";
    }
    if (password.size() > 63) return "Mot de passe trop long (63 caractères au plus).";
    return nullptr;
}

std::string html_escape(const std::string &text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string form_page(const FormInfo &info) {
    std::string p = kHead;
    p += "<title>Démonstrateur ESP32 : WiFi</title>";
    p += kStyle;
    p += "<h1>Démonstrateur ESP32</h1><p>Point d'accès <b>" + html_escape(info.device) + "</b>. ";
    if (info.known.empty()) {
        p += "Aucun réseau WiFi enregistré.";
    } else {
        p += info.known.size() == 1 ? "Réseau WiFi enregistré : " : "Réseaux WiFi enregistrés : ";
        for (size_t i = 0; i < info.known.size(); ++i) {
            if (i) p += ", ";
            p += "<b>" + html_escape(info.known[i]) + "</b>";
            if (i == 0 && info.known.size() > 1) p += " (par défaut)";
        }
        p += info.known.size() == 1 ? ", introuvable ou refusé ; la carte le reteste chaque minute."
                                    : ", introuvables ou refusés ; la carte les reteste chaque minute.";
    }
    p += "</p>";
    if (!info.message.empty()) {
        p += info.message_is_error ? "<p class=\"err\">" : "<p class=\"ok\">";
        p += html_escape(info.message) + "</p>";
    }
    p += "<form method=\"post\" action=\"/save\">"
         "<label for=\"ssid\">Réseau (SSID)</label>"
         "<input type=\"text\" id=\"ssid\" name=\"ssid\" list=\"nets\" maxlength=\"32\" required "
         "autocomplete=\"off\" autocapitalize=\"none\" value=\"" +
         html_escape(info.known.empty() ? std::string() : info.known[0]) + "\"><datalist id=\"nets\">";
    for (const std::string &s : info.visible) p += "<option value=\"" + html_escape(s) + "\">";
    p += "</datalist>"
         "<label for=\"pw\">Mot de passe</label>"
         "<input type=\"password\" id=\"pw\" name=\"password\" maxlength=\"63\" autocomplete=\"off\">"
         "<label><input type=\"checkbox\" onclick=\"pw.type=this.checked?'text':'password'\"> "
         "Afficher le mot de passe</label>"
         "<button>Enregistrer et se connecter</button></form>"
         "<small>La carte essaie ce réseau. Si la connexion réussit, elle l'ajoute aux réseaux "
         "enregistrés comme réseau par défaut et redémarre : le point d'accès disparaît. Sinon, "
         "le point d'accès reste ouvert et cette page indique l'erreur.</small>";
    p += kTail;
    return p;
}

std::string connecting_page(const std::string &ssid) {
    std::string p = kHead;
    p += "<meta http-equiv=\"refresh\" content=\"30;url=/\">"
         "<title>Démonstrateur ESP32 : connexion</title>";
    p += kStyle;
    p += "<h1>Connexion à « " + html_escape(ssid) + " »…</h1>"
         "<p>Si elle réussit, la carte enregistre le réseau et redémarre : le point d'accès "
         "disparaît et l'écran affiche le réseau sur la page Wi-Fi du tableau Système.</p>"
         "<p>Sinon, le point d'accès reste ouvert : s'y reconnecter au besoin. Cette page se "
         "recharge dans 30 s et indique alors l'erreur.</p>";
    p += kTail;
    return p;
}

}  // namespace portal
}  // namespace net
