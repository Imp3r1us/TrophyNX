#pragma once

// The console's HTTPS (net_switch.cpp): libcurl from devkitPro's switch-curl, TLS through the system's ssl service.
// Used by the Steam list fetch (steam_switch.cpp) and the updater (update_switch.cpp).
#include <functional>
#include <string>
#include <vector>

namespace net {

// The console's internet connection (nifm), checked before anything is started.
bool online(std::string& why);

// An app that carries these sources (TrophyNX) and keeps its own sockets and curl running: sessions then use them, and
// never start them again or shut them down.
void useHostNetwork(bool up);

// Sockets and curl's global state, for the lifetime of the object only (nothing to start with useHostNetwork).
struct Session {
    bool ok = false;
    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

// Called while a download runs (about once a second when nothing arrives): false stops it. nullptr: none.
void setTick(std::function<bool()> tick);
bool cancelled();   // the last download was stopped by the tick

// GET with redirects; true only on HTTP 200. headers: "Name: value" lines. max_bytes aborts a bigger body.
bool get(const std::string& url, std::string& body, std::string& why, const std::vector<std::string>& headers = {},
         size_t max_bytes = 16u << 20);

} // namespace net
